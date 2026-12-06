#include "ota_app.h"
#include "boot_flag.h"
#include "flash_partition.h"
#include "ota_protocol.h"
#include "can_port.h"
#include <stdio.h>

#if defined(OTA_APP_SIDE) && defined(BOOT_OTA_TRANSPORT_CAN)

#define OTA_APP_REBOOT_DELAY_MS 500U
#define OTA_APP_READY_RESEND_MS 50U
#define OTA_APP_READY_RESEND_MAX 6U
#define OTA_APP_CONFIRM_DELAY_MS 2000U
#define OTA_APP_HEARTBEAT_MS 1000U

static volatile uint8_t s_reboot_pending=0;
static uint32_t s_reboot_tick=0;
static uint8_t s_ready_resend=0;
static uint32_t s_ready_tick=0;
static uint32_t s_last_req_id=0;
static uint32_t s_last_size=0;
static uint32_t s_last_crc=0;
static uint8_t s_confirm_pending=0;
static uint32_t s_confirm_tick=0;
static uint32_t s_hb_tick=0;

static void OtaApp_SendStatus(uint8_t status,uint32_t req_id,
    uint32_t fw_size,uint32_t fw_crc32)
{
    uint8_t payload[21];
    boot_flag_ts flag;

    BootFlag_Read(&flag);
    if(flag.active_slot!=SLOT_A&&flag.active_slot!=SLOT_B)
    {
        flag.active_slot=SLOT_A;
    }

    payload[0]=status;
    payload[1]=(flag.active_slot==SLOT_A)?SLOT_B:SLOT_A;
    payload[2]=0;
    payload[3]=(uint8_t)(req_id>>24);
    payload[4]=(uint8_t)(req_id>>16);
    payload[5]=(uint8_t)(req_id>>8);
    payload[6]=(uint8_t)req_id;
    payload[7]=(uint8_t)(fw_size>>24);
    payload[8]=(uint8_t)(fw_size>>16);
    payload[9]=(uint8_t)(fw_size>>8);
    payload[10]=(uint8_t)fw_size;
    payload[11]=(uint8_t)(fw_crc32>>24);
    payload[12]=(uint8_t)(fw_crc32>>16);
    payload[13]=(uint8_t)(fw_crc32>>8);
    payload[14]=(uint8_t)fw_crc32;
    for(uint8_t i=15;i<21;i++)
    {
        payload[i]=0;
    }

    OTA_CanSendToHost(CAN_TYPE_BOOT_CTL,payload,sizeof(payload));
}

void OTA_AppConfirm(void)
{
    boot_flag_ts flag;

    if(!s_confirm_pending)
    {
        return;
    }
    BootFlag_Read(&flag);
    if(flag.state!=FLAG_STATE_TRIAL)
    {
        s_confirm_pending=0;
        return;
    }
    flag.state=FLAG_STATE_CONFIRMED;
    flag.try_count=0;
    BootFlag_Write(&flag);
    s_confirm_pending=0;
    printf("[APP]Trial Firmware Confirmed\r\n");
}

void OTA_AppInit(void)
{
    boot_flag_ts flag;

    OTA_CanInit(OTA_DEFAULT_CAN_ADDR);
    BootFlag_Read(&flag);
    s_hb_tick=HAL_GetTick();

    if(flag.state==FLAG_STATE_TRIAL)
    {
        s_confirm_pending=1;
        s_confirm_tick=HAL_GetTick();
        printf("[APP]Trial Firmware Running,Slot:%c\r\n",
            flag.active_slot==SLOT_A?'A':'B');
    }

    if(flag.state==FLAG_STATE_OTA_PENDING)
    {
        s_last_req_id=flag.ota_req_id;
        s_last_size=0;
        s_last_crc=0;
        s_reboot_pending=1;
        s_reboot_tick=HAL_GetTick();
        printf("[APP]Pending OTA Request 0x%08X,Leaving For Bootloader\r\n",
            flag.ota_req_id);
    }
}

void OTA_AppTask(void)
{
    if(s_reboot_pending &&
        (uint32_t)(HAL_GetTick()-s_reboot_tick)>OTA_APP_REBOOT_DELAY_MS)
    {
        printf("[APP]Reset To Bootloader\r\n");
        HAL_Delay(20);
        NVIC_SystemReset();
    }
    if(s_confirm_pending &&
        (uint32_t)(HAL_GetTick()-s_confirm_tick)>OTA_APP_CONFIRM_DELAY_MS)
    {
        OTA_AppConfirm();
    }
    if(s_ready_resend &&
        (uint32_t)(HAL_GetTick()-s_ready_tick)>OTA_APP_READY_RESEND_MS)
    {
        s_ready_resend--;
        s_ready_tick=HAL_GetTick();
        OtaApp_SendStatus(BOOT_ST_UPGRADE_REQ,s_last_req_id,
            s_last_size,s_last_crc);
    }
    if(!s_reboot_pending&&
        (uint32_t)(HAL_GetTick()-s_hb_tick)>OTA_APP_HEARTBEAT_MS)
    {
        uint8_t status=0x01;
        s_hb_tick=HAL_GetTick();
        can_core_send_packet(&g_can_node,CAN_ADDR_BCAST,CAN_TYPE_HEARTBEAT,
            &status,1);
    }
}

uint8_t OTA_AppBusy(void)
{
    return s_reboot_pending;
}

void can_on_packet_received(uint8_t src,const uint8_t *data,uint16_t len)
{
    uint32_t req_id;
    uint32_t fw_size;
    uint32_t fw_crc;

    (void)src;

    if(s_reboot_pending||len<13||data[0]!=OTA_CTRL_START)
    {
        return;
    }

    req_id=((uint32_t)data[1]<<24)|((uint32_t)data[2]<<16)|
        ((uint32_t)data[3]<<8)|(uint32_t)data[4];
    fw_size=((uint32_t)data[5]<<24)|((uint32_t)data[6]<<16)|
        ((uint32_t)data[7]<<8)|(uint32_t)data[8];
    fw_crc=((uint32_t)data[9]<<24)|((uint32_t)data[10]<<16)|
        ((uint32_t)data[11]<<8)|(uint32_t)data[12];

    if(fw_size==0||fw_size>SLOT_SIZE)
    {
        printf("[APP]OTA Request Size Invalid:%u\r\n",fw_size);
        OtaApp_SendStatus(BOOT_ST_ERROR,req_id,fw_size,fw_crc);
        return;
    }

    BootFlag_SetOtaPending(req_id,fw_size,fw_crc,SLOT_NONE);

    s_last_req_id=req_id;
    s_last_size=fw_size;
    s_last_crc=fw_crc;
    s_reboot_pending=1;
    s_reboot_tick=HAL_GetTick();
    s_ready_resend=OTA_APP_READY_RESEND_MAX;
    s_ready_tick=HAL_GetTick();

    printf("[APP]OTA Request 0x%08X Accepted,Size:%u,CRC:0x%08X\r\n",
        req_id,fw_size,fw_crc);
    OtaApp_SendStatus(BOOT_ST_UPGRADE_REQ,req_id,fw_size,fw_crc);
}

#else

void OTA_AppInit(void) {}
void OTA_AppTask(void) {}
uint8_t OTA_AppBusy(void) {return 0;}
void OTA_AppConfirm(void) {}

#endif