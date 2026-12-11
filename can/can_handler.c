#include "can_handler.h"
#include "can_port.h"
#include <stdio.h>
#include <string.h>

#if defined(BOOT_OTA_TRANSPORT_CAN)
#include "ota_protocol.h"
#endif

#ifdef OTA_APP_SIDE
extern void otarx_notify(const uint8_t *data, uint16_t len);
#endif

void can_on_ota_frame(uint32_t ext_id,const uint8_t *data,uint8_t dlc)
{
#if defined(BOOT_OTA_TRANSPORT_CAN)
    ota_can_rx_frame((uint8_t)((ext_id>>16)&0xFF),data,dlc);
#else
    (void)ext_id;
    (void)data;
    (void)dlc;
#endif
}

void can_on_packet_received(uint8_t src,const uint8_t *data,uint16_t len)
{
    (void)src;

#ifdef OTA_APP_SIDE
    otarx_notify(data,len);
#else
    (void)data;
    (void)len;
#endif
}

void can_on_packet_heartbeat(uint8_t src,const uint8_t *data,uint8_t dlc)
{
    (void)src;
    (void)data;
    (void)dlc;
}

void can_on_packet_result(uint8_t dst,uint8_t pkt_seq,uint8_t status)
{
    (void)dst;
    (void)pkt_seq;
    (void)status;
}