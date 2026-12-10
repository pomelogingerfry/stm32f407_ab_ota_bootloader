#include "ota_app.h"
#include "boot_flag.h"
#include "ota_protocol.h"
#include "can_port.h"
#include <stdio.h>

#if defined(OTA_APP_SIDE) && defined(BOOT_OTA_TRANSPORT_CAN)

static uint32_t s_hb_tick=0;

void OTA_AppInit(void)
{
    boot_flag_ts flag;

    OTA_CanInit(OTA_DEFAULT_CAN_ADDR);
    BootFlag_Read(&flag);
    s_hb_tick=HAL_GetTick();

    printf("[APP]Flag magic=0x%08X seq=%u state=%u slot=%u crc=0x%08X\r\n",
        (unsigned)flag.magic,(unsigned)flag.seq,(unsigned)flag.state,
        (unsigned)flag.active_slot,(unsigned)flag.flag_crc);

    if(flag.state==FLAG_STATE_TRIAL)
    {
        flag.state=FLAG_STATE_CONFIRMED;
        flag.try_count=0;
        BootFlag_Write(&flag);
        printf("[APP]Trial Firmware Confirmed\r\n");
    }
}

void OTA_AppTask(void)
{
    if((uint32_t)(HAL_GetTick()-s_hb_tick)>1000U)
    {
        uint8_t status=0x01;
        s_hb_tick=HAL_GetTick();
        can_core_send_packet(&g_can_node,CAN_ADDR_BCAST,CAN_TYPE_HEARTBEAT,
            &status,1);
    }
}

uint8_t OTA_AppBusy(void)
{
    return 0;
}

void OTA_AppConfirm(void) {}

#else

void OTA_AppInit(void) {}
void OTA_AppTask(void) {}
uint8_t OTA_AppBusy(void) {return 0;}
void OTA_AppConfirm(void) {}

#endif