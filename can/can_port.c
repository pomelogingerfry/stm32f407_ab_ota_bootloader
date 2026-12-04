#include "can_port.h"
#include "main.h"
#include <stdio.h>

#define CAN_LOOPBACK_TEST 0

extern CAN_HandleTypeDef hcan1;
CanNode_ts g_can_node;
static volatile uint8_t s_busoff_flag=0;

static void can_filter_add(CAN_HandleTypeDef *hcan,uint32_t bank,uint8_t dst_addr)
{
    uint32_t id=CAN_ID_PACK(0x00,dst_addr,0x00);
    uint32_t mask=0xFF000000UL|0x000000FFUL;

#if CAN_LOOPBACK_TEST
    id=0;
    mask=0;
#endif

    CAN_FilterTypeDef f={0};
    f.FilterBank=bank;
    f.FilterMode=CAN_FILTERMODE_IDMASK;
    f.FilterScale=CAN_FILTERSCALE_32BIT;
    f.FilterFIFOAssignment=CAN_RX_FIFO0;
    f.FilterActivation=ENABLE;
    f.FilterIdHigh=(uint16_t)((id>>13)&0xFFFF);
    f.FilterIdLow=(uint16_t)((id<<3)&0xFFFF);
    f.FilterMaskIdHigh=(uint16_t)((mask>>13)&0xFFFF);
    f.FilterMaskIdLow=(uint16_t)((mask<<3)&0xFFFF);

    HAL_CAN_ConfigFilter(hcan,&f);
}

void can_port_init(uint8_t local_addr)
{
    g_can_node.local_addr=local_addr;

#if CAN_LOOPBACK_TEST
    HAL_CAN_Stop(&hcan1);
    hcan1.Init.Mode=CAN_MODE_LOOPBACK;
    if(HAL_CAN_Init(&hcan1)!=HAL_OK)
    {
        printf("[CAN]Init FAILED\r\n");
        return;
    }
    printf("[CAN]Init OK, Mode=LOOPBACK\r\n");
#else
    HAL_CAN_Stop(&hcan1);
    hcan1.Init.Mode=CAN_MODE_NORMAL;
    if(HAL_CAN_Init(&hcan1)!=HAL_OK)
    {
        printf("[CAN]Init FAILED\r\n");
        return;
    }
    printf("[CAN]Init OK, Mode=NORMAL\r\n");
#endif

    can_filter_add(&hcan1,0,local_addr);
    can_filter_add(&hcan1,1,CAN_ADDR_BCAST);

    if(HAL_CAN_Start(&hcan1)!=HAL_OK)
    {
        printf("[CAN]Start FAILED\r\n");
        return;
    }
    printf("[CAN]Start OK\r\n");

    HAL_CAN_ActivateNotification(&hcan1,
        CAN_IT_RX_FIFO0_MSG_PENDING|
        CAN_IT_TX_MAILBOX_EMPTY|
        CAN_IT_BUSOFF);
}

int can_port_send(uint32_t ext_id,const uint8_t *data,uint8_t dlc)
{
    CAN_TxHeaderTypeDef tx={0};
    uint32_t ok_mask=0;
    uint32_t rqcp_mask=0;
    tx.ExtId=ext_id;
    tx.IDE=CAN_ID_EXT;
    tx.RTR=CAN_RTR_DATA;
    tx.DLC=dlc;

    uint32_t t0=HAL_GetTick();
    while(HAL_CAN_GetTxMailboxesFreeLevel(&hcan1)==0)
    {
        if(HAL_GetTick()-t0>20)
        {
            return -1;
        }
    }

    uint32_t mailbox;
    if(HAL_CAN_AddTxMessage(&hcan1,&tx,(uint8_t *)data,&mailbox)!=HAL_OK)
    {
        return -2;
    }

    if(mailbox==CAN_TX_MAILBOX0)
    {
        ok_mask=CAN_TSR_TXOK0;
        rqcp_mask=CAN_TSR_RQCP0;
    }
    else if(mailbox==CAN_TX_MAILBOX1)
    {
        ok_mask=CAN_TSR_TXOK1;
        rqcp_mask=CAN_TSR_RQCP1;
    }
    else
    {
        ok_mask=CAN_TSR_TXOK2;
        rqcp_mask=CAN_TSR_RQCP2;
    }

    while((hcan1.Instance->TSR&ok_mask)==0)
    {
        if(HAL_GetTick()-t0>20)
        {
            hcan1.Instance->TSR=rqcp_mask;
            return -3;
        }
    }

    hcan1.Instance->TSR=rqcp_mask;
    return 0;
}

uint32_t can_port_get_tick(void){return HAL_GetTick();}

uint32_t can_port_error_state(void)
{
    return HAL_CAN_GetError(&hcan1);
}

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)
{
    CAN_RxHeaderTypeDef rx;
    CanFrame_ts f;
    while(HAL_CAN_GetRxMessage(hcan,CAN_RX_FIFO0,&rx,f.data)==HAL_OK)
    {
        if(rx.IDE==CAN_ID_EXT)
        {
            f.id=rx.ExtId;
            f.dlc=rx.DLC;
            can_core_rb_push(&g_can_node,&f);
        }
    }
}

void HAL_CAN_ErrorCallback(CAN_HandleTypeDef *hcan)
{
    uint32_t err=HAL_CAN_GetError(hcan);
    if(err&HAL_CAN_ERROR_BOF)
    {
        s_busoff_flag=1;
    }
}

void can_port_health_monitor(void)
{
    if(s_busoff_flag)
    {
        s_busoff_flag=0;
        HAL_CAN_Stop(&hcan1);
        HAL_CAN_Init(&hcan1);
        can_filter_add(&hcan1,0,g_can_node.local_addr);
        can_filter_add(&hcan1,1,CAN_ADDR_BCAST);
        HAL_CAN_Start(&hcan1);
        HAL_CAN_ActivateNotification(&hcan1,CAN_IT_RX_FIFO0_MSG_PENDING|CAN_IT_BUSOFF);
    }
}