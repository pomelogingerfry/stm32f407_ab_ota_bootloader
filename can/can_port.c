#include "can_port.h"
#include "main.h"
#include <stdio.h>
#include <string.h>
#if defined(BOOT_OTA_TRANSPORT_CAN)
#include "ota_protocol.h"
#endif

#define CAN_LOOPBACK_TEST 0

extern CAN_HandleTypeDef hcan1;
CanNode_ts g_can_node;
static volatile uint8_t s_busoff_flag=0;

static void can_filter_add(CAN_HandleTypeDef *hcan,uint32_t bank,uint32_t id,uint32_t mask)
{
#if CAN_LOOPBACK_TEST
    id=0;
    mask=0;
#endif

    CAN_FilterTypeDef f;
    memset(&f,0,sizeof(f));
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

static const uint8_t k_can_local_types[]={
    CAN_TYPE_DATA,CAN_TYPE_ACK,CAN_TYPE_HEARTBEAT,
    CAN_TYPE_CTRL,CAN_TYPE_BOOT_CTL
};

static void can_filters_config(uint8_t local_addr)
{
    uint32_t bank=0;

    for(uint8_t i=0;i<(uint8_t)(sizeof(k_can_local_types)/sizeof(k_can_local_types[0]));i++)
    {
        uint32_t id=CAN_ID_PACK(CAN_ADDR_HOST,local_addr,k_can_local_types[i]);
        can_filter_add(&hcan1,bank,id,0xFFFFFFUL);
        bank++;
    }

    can_filter_add(&hcan1,bank,
        CAN_ID_PACK(CAN_ADDR_HOST,CAN_ADDR_BCAST,0x00U),0xFF00FF00UL);
    bank++;

#if defined(BOOT_OTA_TRANSPORT_CAN)
    can_filter_add(&hcan1,bank,
        (OTA_CAN_PREFIX<<24)|CAN_ID_PACK(CAN_ADDR_HOST,local_addr,OTA_CAN_TYPE_DATA),
        0xFF00FFFFUL);
    bank++;
    can_filter_add(&hcan1,bank,
        (OTA_CAN_PREFIX<<24)|CAN_ID_PACK(CAN_ADDR_HOST,CAN_ADDR_HOST,OTA_CAN_TYPE_DATA),
        0xFFFFFF00UL);
    bank++;
#endif

    can_filter_add(&hcan1,bank,0x00000000UL,0x00000000UL);
}

static void can_hw_reset(void)
{
    __HAL_RCC_CAN1_FORCE_RESET();
    __HAL_RCC_CAN1_RELEASE_RESET();
    __HAL_RCC_CAN1_CLK_ENABLE();
}

void can_port_init(uint8_t local_addr)
{
    can_core_init(&g_can_node,local_addr);
    s_busoff_flag=0;

    can_hw_reset();

    hcan1.Instance=CAN1;

#if CAN_LOOPBACK_TEST
    hcan1.Init.Mode=CAN_MODE_LOOPBACK;
#else
    hcan1.Init.Mode=CAN_MODE_NORMAL;
#endif

    hcan1.State=HAL_CAN_STATE_RESET;
    hcan1.ErrorCode=HAL_CAN_ERROR_NONE;

    if(HAL_CAN_Init(&hcan1)!=HAL_OK)
    {
        printf("[CAN]Init FAILED, err=0x%08X\r\n",(unsigned)hcan1.ErrorCode);
        return;
    }
    printf("[CAN]Init OK, Mode=NORMAL\r\n");

    can_filters_config(local_addr);

    if(HAL_CAN_Start(&hcan1)==HAL_OK)
    {
        printf("[CAN]Start OK\r\n");
    }
    else
    {
        printf("[CAN]Start FAILED, state=%d err=0x%08X MSR=0x%08X\r\n",
            (int)hcan1.State,(unsigned)HAL_CAN_GetError(&hcan1),
            (unsigned)CAN1->MSR);

        can_hw_reset();

        hcan1.State=HAL_CAN_STATE_RESET;
        hcan1.ErrorCode=HAL_CAN_ERROR_NONE;

        if(HAL_CAN_Init(&hcan1)!=HAL_OK)
        {
            printf("[CAN]Reinit FAILED\r\n");
            return;
        }

        can_filters_config(local_addr);

        if(HAL_CAN_Start(&hcan1)==HAL_OK)
        {
            printf("[CAN]Start OK after hw reset\r\n");
        }
        else
        {
            printf("[CAN]Start STILL FAILED MSR=0x%08X\r\n",(unsigned)CAN1->MSR);

            CLEAR_BIT(CAN1->MCR,CAN_MCR_SLEEP);
            CLEAR_BIT(CAN1->MCR,CAN_MCR_INRQ);
            {
                uint32_t guard=200000U;
                while((CAN1->MSR&CAN_MSR_INAK)!=0U)
                {
                    if(--guard==0U)
                    {
                        break;
                    }
                }
            }

            if((CAN1->MSR&CAN_MSR_INAK)!=0U)
            {
                printf("[CAN]Manual Wake FAILED MSR=0x%08X\r\n",(unsigned)CAN1->MSR);
                return;
            }

            hcan1.State=HAL_CAN_STATE_LISTENING;
            printf("[CAN]Start OK (manual wake) MSR=0x%08X\r\n",(unsigned)CAN1->MSR);
        }
    }

    HAL_CAN_ActivateNotification(&hcan1,
        CAN_IT_RX_FIFO0_MSG_PENDING|
        CAN_IT_TX_MAILBOX_EMPTY|
        CAN_IT_BUSOFF);
}

void can_port_deinit(void)
{
    HAL_CAN_DeactivateNotification(&hcan1,
        CAN_IT_RX_FIFO0_MSG_PENDING|
        CAN_IT_TX_MAILBOX_EMPTY|
        CAN_IT_BUSOFF);

    can_hw_reset();

    HAL_CAN_Stop(&hcan1);
    HAL_CAN_DeInit(&hcan1);
    __HAL_RCC_CAN1_FORCE_RESET();
    __HAL_RCC_CAN1_RELEASE_RESET();
    __HAL_CAN_CLEAR_FLAG(&hcan1,CAN_FLAG_ERRI);
    s_busoff_flag=0;
}

int can_port_send(uint32_t ext_id,const uint8_t *data,uint8_t dlc)
{
    CAN_TxHeaderTypeDef tx;
    uint32_t ok_mask=0;
    uint32_t rqcp_mask=0;
    uint32_t mailbox;
    uint32_t t0;

    memset(&tx,0,sizeof(tx));
    tx.ExtId=ext_id;
    tx.IDE=CAN_ID_EXT;
    tx.RTR=CAN_RTR_DATA;
    tx.DLC=dlc;

    t0=HAL_GetTick();
    while(HAL_CAN_GetTxMailboxesFreeLevel(&hcan1)==0)
    {
        if(HAL_GetTick()-t0>20)
        {
            return -1;
        }
    }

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

    while((hcan1.Instance->TSR&rqcp_mask)==0)
    {
        if(HAL_GetTick()-t0>20)
        {
            hcan1.Instance->TSR=rqcp_mask;
            return -3;
        }
    }
    if(hcan1.Instance->TSR&ok_mask)
    {
        hcan1.Instance->TSR|=rqcp_mask;
        return 0;
    }
    else
    {
        hcan1.Instance->TSR|=rqcp_mask;
        return -4;
    }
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
    __HAL_CAN_CLEAR_FLAG(hcan,CAN_FLAG_ERRI);
    hcan->ErrorCode=HAL_CAN_ERROR_NONE;
}

void can_port_health_monitor(void)
{
    if(s_busoff_flag)
    {
        s_busoff_flag=0;
        printf("[CAN]BusOff,Recovering...\r\n");
        can_port_init(g_can_node.local_addr);
    }
}

