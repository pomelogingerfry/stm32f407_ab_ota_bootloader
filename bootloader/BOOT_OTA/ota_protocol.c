#include "ota_protocol.h"
#include <string.h>
#include <stdio.h>

volatile uint8_t ota_rx_flag=0;

OTA_Packet_ts ota_packet;

typedef enum{
    RX_WAIT_H0,RX_WAIT_H1,RX_WAIT_CMD,RX_WAIT_SEQ_H,RX_WAIT_SEQ_L,
    RX_WAIT_LEN_H,RX_WAIT_LEN_L,RX_WAIT_DATA,RX_WAIT_CRC
}RXstate_te;

static RXstate_te rx_state=RX_WAIT_H0;
static uint16_t rx_idx=0;
static uint32_t pack_crc_calc=0;
static uint8_t crc_buf[4];
static uint8_t crc_idx=0;

static uint32_t protocol_CRC32_clac(uint32_t crc,uint8_t data)
{
    crc^=data;
    for(int a=0;a<8;a++)
    {
        crc=(crc>>1)^(0xEDB88320&(-(crc&1)));
    }
    return crc;
}

uint16_t OTA_Protocol_Parse(uint8_t *buf,uint16_t size)
{
    for(uint16_t i=0;i<size;i++)
    {
        uint8_t byte=buf[i];

        switch(rx_state){
            case RX_WAIT_H0:
            if(byte==OTA_HEADER_0)rx_state=RX_WAIT_H1;
            break;

            case RX_WAIT_H1:
            if(byte==OTA_HEADER_1)
            {
                rx_state=RX_WAIT_CMD;
                pack_crc_calc=0xFFFFFFFF;
            }else if(byte==OTA_HEADER_0)
            {
                rx_state=RX_WAIT_H1;
            }else
            {
                rx_state=RX_WAIT_H0;
            }
            break;

            case RX_WAIT_CMD:
            ota_packet.cmd=byte;
            pack_crc_calc=protocol_CRC32_clac(pack_crc_calc,byte);
            rx_state=RX_WAIT_SEQ_H;
            break;

            case RX_WAIT_SEQ_H:
            ota_packet.seq=(uint16_t)byte<<8;
            pack_crc_calc=protocol_CRC32_clac(pack_crc_calc,byte);
            rx_state=RX_WAIT_SEQ_L;
            break;

            case RX_WAIT_SEQ_L:
            ota_packet.seq|=byte;
            pack_crc_calc=protocol_CRC32_clac(pack_crc_calc,byte);
            rx_state=RX_WAIT_LEN_H;
            break;

            case RX_WAIT_LEN_H:
            ota_packet.len=(uint16_t)byte<<8;
            pack_crc_calc=protocol_CRC32_clac(pack_crc_calc,byte);
            rx_state=RX_WAIT_LEN_L;
            break;

            case RX_WAIT_LEN_L:
            ota_packet.len|=byte;
            pack_crc_calc=protocol_CRC32_clac(pack_crc_calc,byte);
            if(ota_packet.len>OTA_MAX_DATA_LEN)
            {
                rx_state=RX_WAIT_H0;
            }else if(ota_packet.len==0)
            {
                rx_idx=0;
                crc_idx=0;
                rx_state=RX_WAIT_CRC;
            }else
            {
                rx_idx=0;
                rx_state=RX_WAIT_DATA;
            }
            break;

            case RX_WAIT_DATA:
            if(rx_idx<OTA_MAX_DATA_LEN)
            {
                ota_packet.data[rx_idx]=byte;
            }
            rx_idx++;
            pack_crc_calc=protocol_CRC32_clac(pack_crc_calc,byte);
            if(rx_idx>=ota_packet.len)
            {
                crc_idx=0;
                rx_state=RX_WAIT_CRC;
            }
            break;

            case RX_WAIT_CRC:
            crc_buf[crc_idx++]=byte;
            if(crc_idx>=4)
            {
                uint32_t recv_crc=((uint32_t)crc_buf[0]<<24)|((uint32_t)crc_buf[1]<<16)|
                ((uint32_t)crc_buf[2]<<8)|(uint32_t)crc_buf[3];
                uint32_t calc_crc=pack_crc_calc^0xFFFFFFFFU;

                rx_state=RX_WAIT_H0;
                if(recv_crc==calc_crc)
                {
                    ota_rx_flag=1;
                    OTA_Protocol_SendAck(ota_packet.seq,0);
                    return (uint16_t)(size-i-1U);
                }
                else
                {
                    OTA_Protocol_SendAck(ota_packet.seq,1);
                }
            }
            break;
            default:
            rx_state=RX_WAIT_H0;
            break;
        }
    }
    return 0;
}

void OTA_Protocol_SendAck(uint16_t seq,uint8_t status)
{
    OTA_Transport_SendFrame(OTA_CMD_ACK,seq,&status,1);
}

#ifndef BOOT_OTA_TRANSPORT_CAN

extern UART_HandleTypeDef huart3;

void OTA_Transport_SendFrame(uint8_t cmd,uint16_t seq,
    const uint8_t *payload,uint16_t len)
{
    uint8_t head[7];
    uint8_t crc_b[4];
    uint8_t dummy;
    uint32_t crc;

    if(len>OTA_MAX_DATA_LEN)
    {
        return;
    }
    if(payload==NULL&&len>0)
    {
        payload=&dummy;
    }

    head[0]=OTA_HEADER_0;
    head[1]=OTA_HEADER_1;
    head[2]=cmd;
    head[3]=(uint8_t)(seq>>8);
    head[4]=(uint8_t)(seq&0xFF);
    head[5]=(uint8_t)(len>>8);
    head[6]=(uint8_t)(len&0xFF);

    crc=0xFFFFFFFF;
    for(uint8_t i=2;i<7;i++)
    {
        crc=protocol_CRC32_clac(crc,head[i]);
    }
    for(uint16_t i=0;i<len;i++)
    {
        crc=protocol_CRC32_clac(crc,payload[i]);
    }
    crc^=0xFFFFFFFFU;
    crc_b[0]=(uint8_t)(crc>>24);
    crc_b[1]=(uint8_t)(crc>>16);
    crc_b[2]=(uint8_t)(crc>>8);
    crc_b[3]=(uint8_t)crc;

    HAL_UART_Transmit(&huart3,head,sizeof(head),100);
    if(len>0)
    {
        HAL_UART_Transmit(&huart3,(uint8_t*)payload,len,100);
    }
    HAL_UART_Transmit(&huart3,crc_b,sizeof(crc_b),100);
}

#else

static uint8_t s_ota_can_addr=CAN_ADDR_BOARD_A;
static OtaCanCtx_ts s_ota_rx;

void OTA_CanInit(uint8_t local_addr)
{
    s_ota_can_addr=local_addr;
    can_port_init(local_addr);
    OTA_CanResetRx();
}

void OTA_CanResetRx(void)
{
    memset(&s_ota_rx,0,sizeof(s_ota_rx));
}

void OTA_CanSendToHost(uint8_t type,const uint8_t *payload,uint16_t len)
{
    OTA_Transport_SendRaw((OTA_CAN_PREFIX<<24)|
        CAN_ID_PACK(s_ota_can_addr,CAN_ADDR_HOST,type),type,payload,len);
}

void OTA_Transport_SendRaw(uint32_t ext_id,uint8_t type,
    const uint8_t *payload,uint16_t len)
{
    uint16_t total;
    uint8_t dummy;

    (void)type;

    if(payload==NULL&&len>0)
    {
        payload=&dummy;
    }
    if(len>OTA_CAN_PKT_BUF_LEN)
    {
        return;
    }

    total=(uint16_t)((len+OTA_CAN_BYTES_PER_FRAME-1)/OTA_CAN_BYTES_PER_FRAME);
    if(total==0)
    {
        total=1;
    }

    for(uint16_t i=0;i<total;i++)
    {
        uint16_t off=(uint16_t)(i*OTA_CAN_BYTES_PER_FRAME);
        uint16_t rest=(uint16_t)(len-off);
        uint8_t clen;
        uint8_t frame[OTA_CAN_FRAME_DLC];

        if(rest>OTA_CAN_BYTES_PER_FRAME)
        {
            clen=OTA_CAN_BYTES_PER_FRAME;
        }
        else
        {
            clen=(uint8_t)rest;
        }

        memset(frame,0,sizeof(frame));
        if(i==(uint16_t)(total-1))
        {
            frame[0]=(uint8_t)(OTA_CAN_FRAG_LAST_SEQ&0xFF);
            frame[1]=(uint8_t)(OTA_CAN_FRAG_LAST_SEQ>>8);
        }
        else
        {
            frame[0]=(uint8_t)(i&0xFF);
            frame[1]=(uint8_t)(i>>8);
        }
        if(clen>0)
        {
            memcpy(&frame[2],&payload[off],clen);
        }

        if(can_port_send(ext_id,frame,OTA_CAN_FRAME_DLC)!=0)
        {
            return;
        }
    }
}

void OTA_Transport_SendFrame(uint8_t cmd,uint16_t seq,
    const uint8_t *payload,uint16_t len)
{
    static uint8_t pkt[OTA_CAN_PKT_BUF_LEN];
    uint32_t ext_id;
    uint32_t crc;
    uint8_t dummy;
    uint16_t total_len;
    uint16_t total;

    if(len>OTA_MAX_DATA_LEN)
    {
        return;
    }
    if(payload==NULL&&len>0)
    {
        payload=&dummy;
    }
    if(((uint32_t)len+11UL)>(uint32_t)OTA_CAN_PKT_BUF_LEN)
    {
        return;
    }

    pkt[0]=OTA_HEADER_0;
    pkt[1]=OTA_HEADER_1;
    pkt[2]=cmd;
    pkt[3]=(uint8_t)(seq>>8);
    pkt[4]=(uint8_t)(seq&0xFF);
    pkt[5]=(uint8_t)(len>>8);
    pkt[6]=(uint8_t)(len&0xFF);
    memcpy(&pkt[7],payload,len);

    crc=0xFFFFFFFF;
    for(uint16_t i=2;i<(uint16_t)(7U+len);i++)
    {
        crc=protocol_CRC32_clac(crc,pkt[i]);
    }
    crc^=0xFFFFFFFFU;
    pkt[7+len]=(uint8_t)(crc>>24);
    pkt[8+len]=(uint8_t)(crc>>16);
    pkt[9+len]=(uint8_t)(crc>>8);
    pkt[10+len]=(uint8_t)crc;

    total_len=(uint16_t)(11U+len);
    total=(uint16_t)((total_len+OTA_CAN_BYTES_PER_FRAME-1)/OTA_CAN_BYTES_PER_FRAME);

    ext_id=(OTA_CAN_PREFIX<<24)|
        CAN_ID_PACK(s_ota_can_addr,CAN_ADDR_HOST,OTA_CAN_TYPE_DATA);

    for(uint16_t i=0;i<total;i++)
    {
        uint16_t off=(uint16_t)(i*OTA_CAN_BYTES_PER_FRAME);
        uint16_t rest=(uint16_t)(total_len-off);
        uint8_t clen=(uint8_t)((rest>OTA_CAN_BYTES_PER_FRAME)?
            OTA_CAN_BYTES_PER_FRAME:rest);
        uint8_t frame[OTA_CAN_FRAME_DLC];

        memset(frame,0,sizeof(frame));
        if(i==(uint16_t)(total-1))
        {
            frame[0]=(uint8_t)(OTA_CAN_FRAG_LAST_SEQ&0xFF);
            frame[1]=(uint8_t)(OTA_CAN_FRAG_LAST_SEQ>>8);
        }
        else
        {
            frame[0]=(uint8_t)(i&0xFF);
            frame[1]=(uint8_t)(i>>8);
        }
        memcpy(&frame[2],&pkt[off],clen);

        if(can_port_send(ext_id,frame,OTA_CAN_FRAME_DLC)!=0)
        {
            return;
        }
    }
}

void ota_can_rx_frame(uint8_t src,const uint8_t *data,uint8_t dlc)
{
    uint16_t seq;
    uint8_t clen;

    if(dlc<2)
    {
        return;
    }
    seq=(uint16_t)(((uint16_t)data[1]<<8)|data[0]);

    if(seq==0)
    {
        s_ota_rx.len=0;
        s_ota_rx.expect_seq=0;
        s_ota_rx.src=src;
        s_ota_rx.done=0;
        s_ota_rx.active=1;
        s_ota_rx.last_tick=can_port_get_tick();
    }
    if(!s_ota_rx.active)
    {
        return;
    }
    if(s_ota_rx.src!=src)
    {
        return;
    }
    if(seq!=(uint16_t)s_ota_rx.expect_seq&&seq!=OTA_CAN_FRAG_LAST_SEQ)
    {
        s_ota_rx.active=0;
        return;
    }

    clen=(uint8_t)(dlc-2U);
    if(clen>OTA_CAN_BYTES_PER_FRAME)
    {
        clen=OTA_CAN_BYTES_PER_FRAME;
    }
    if((uint32_t)(s_ota_rx.len+clen)>(uint32_t)OTA_CAN_PKT_BUF_LEN)
    {
        s_ota_rx.active=0;
        return;
    }
    memcpy(&s_ota_rx.buf[s_ota_rx.len],(const void*)&data[2],clen);
    s_ota_rx.len=(uint16_t)(s_ota_rx.len+clen);

    if(seq==OTA_CAN_FRAG_LAST_SEQ)
    {
        uint16_t real_len=s_ota_rx.len;

        s_ota_rx.active=0;
        s_ota_rx.done=1;

        if(s_ota_rx.len>=7&&s_ota_rx.buf[0]==OTA_HEADER_0&&s_ota_rx.buf[1]==OTA_HEADER_1)
        {
            uint16_t plen=(uint16_t)(((uint16_t)s_ota_rx.buf[5]<<8)|s_ota_rx.buf[6]);

            if(plen<=OTA_MAX_DATA_LEN&&(uint32_t)(11U+plen)<=s_ota_rx.len)
            {
                real_len=(uint16_t)(11U+plen);
            }
        }
        printf("[OTA]RX pkt done,len=%u real=%u\r\n",
            (unsigned)s_ota_rx.len,(unsigned)real_len);
        if(real_len>0)
        {
            OTA_Protocol_Parse(s_ota_rx.buf,real_len);
        }
        s_ota_rx.len=0;
        return;
    }
    s_ota_rx.expect_seq=(uint16_t)(s_ota_rx.expect_seq+1U);
}

void OTA_CanPoll(void)
{
    can_core_rx_poll(&g_can_node);

    if(s_ota_rx.active&&
        (can_port_get_tick()-s_ota_rx.last_tick)>OTA_CAN_REASM_TIMEOUT_MS)
    {
        s_ota_rx.active=0;
    }
}

#endif