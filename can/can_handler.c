#include "can_handler.h"
#include "can_port.h"
#include <stdio.h>
#include <string.h>

#if !defined(OTA_APP_SIDE)

#if defined(BOOT_OTA_TRANSPORT_CAN)
#include "ota_protocol.h"
#include "state_machine.h"
#endif

void can_on_packet_received(uint8_t src,const uint8_t *data,uint16_t len)
{
#if defined(BOOT_OTA_TRANSPORT_CAN)
    uint8_t cmd;

    if(len<1)
    {
        return;
    }
    cmd=data[0];
    if(!StateMachine_IsIdle())
    {
        return;
    }
    if(cmd==OTA_CTRL_START)
    {
        if(len<13)
        {
            return;
        }
        uint32_t req_id=((uint32_t)data[1]<<24)|((uint32_t)data[2]<<16)|
            ((uint32_t)data[3]<<8)|(uint32_t)data[4];
        uint32_t fw_size=((uint32_t)data[5]<<24)|((uint32_t)data[6]<<16)|
            ((uint32_t)data[7]<<8)|(uint32_t)data[8];
        uint32_t fw_crc=((uint32_t)data[9]<<24)|((uint32_t)data[10]<<16)|
            ((uint32_t)data[11]<<8)|(uint32_t)data[12];

        printf("[CAN]Upgrade Request Req:0x%08X,Size:%u,CRC:0x%08X\r\n",
            req_id,fw_size,fw_crc);
        StateMachine_RequestUpgrade(req_id,fw_size,fw_crc);
        StateMachine_SendProgress();
    }
    return;
#else
    (void)src;
    (void)data;
    (void)len;
#endif
}

#endif

void can_on_ota_frame(uint32_t ext_id,const uint8_t *data,uint8_t dlc)
{
#if defined(BOOT_OTA_TRANSPORT_CAN) && !defined(OTA_APP_SIDE)
    ota_can_rx_frame((uint8_t)((ext_id>>16)&0xFF),data,dlc);
#else
    (void)ext_id;
    (void)data;
    (void)dlc;
#endif
}

void can_on_packet_heartbeat(uint8_t src,const uint8_t *data,uint8_t dlc)
{
    (void)src;
    (void)data;
    (void)dlc;
}

void can_on_ctrl_frame(uint32_t ext_id,const uint8_t *data,uint8_t dlc)
{
    static uint8_t buf[64];
    static uint16_t buf_len=0;
    static uint16_t expect_seq=0;
    static uint8_t active=0;
    uint16_t seq;
    uint8_t clen;
    uint8_t src;

    (void)ext_id;

    if(dlc<2||dlc>8)
    {
        return;
    }
    seq=(uint16_t)(((uint16_t)data[1]<<8)|data[0]);

    if(seq==0)
    {
        buf_len=0;
        expect_seq=0;
        active=1;
    }
    if(!active)
    {
        return;
    }
    if(seq!=0xFFFFU&&seq!=expect_seq)
    {
        active=0;
        return;
    }

    clen=(uint8_t)(dlc-2U);
    if((uint16_t)buf_len+clen>(uint16_t)sizeof(buf))
    {
        active=0;
        return;
    }
    memcpy(&buf[buf_len],(const void*)&data[2],clen);
    buf_len=(uint16_t)(buf_len+clen);

    if(seq!=0xFFFFU)
    {
        expect_seq++;
        return;
    }

    active=0;
    src=(uint8_t)((ext_id>>16)&0xFF);
    can_on_packet_received(src,buf,buf_len);
    buf_len=0;
}

void can_on_packet_result(uint8_t dst,uint8_t pkt_seq,uint8_t status)
{
    (void)dst;
    (void)pkt_seq;
    (void)status;
}