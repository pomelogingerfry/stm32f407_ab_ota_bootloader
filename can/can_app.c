#include "can_protocol.h"
#include "can_app.h"
#include <stdio.h>

extern CAN_HandleTypeDef hcan1;

static CAN_RxHeaderTypeDef rx_header;
static uint8_t rx_data[8];
static volatile uint8_t rx_flag=0;

void CAN_App_Init(void)
{
    HAL_CAN_Start(&hcan1);

    HAL_CAN_ActivateNotification(&hcan1,CAN_IT_RX_FIFO0_MSG_PENDING);

}

void HAL_CAN_Get_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
    if(hcan->Instance==CAN1)
    {
        HAL_CAN_GetRxMessage(hcan,CAN_RX_FIFO0,&rx_header,rx_data);
        rx_flag=1;
    }
}

void CAN_App_Process(void)
{
    if(rx_flag==0)return;

    rx_flag=0;
    uint32_t ext_id=rx_header.ExtId;
    uint8_t src=CAN_ID_GET_SRC(ext_id);
    uint8_t dst=CAN_ID_GET_DST(ext_id);
    uint8_t type=CAN_ID_GET_TYPE(ext_id);

    if(type==CAN_TYPE_DATA&&(dst==CAN_ADDR_BOARD_A||dst==CAN_ADDR_BCAST))
    {
        printf("\r\n[CAN-RX]SRC:0x%02X,DST:0x%02X,DLC:%d\r\n",src,dst,rx_header.DLC);
        
        printf("RAW DATA:");
        for(int i=0;i<rx_header.DLC;i++)
        {
            printf("%02X",rx_data[i]);
        }
        printf("\r\n");
    }
}