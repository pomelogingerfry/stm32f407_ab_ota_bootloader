#include "can_handler.h"
#include "can_port.h"
#include <stdio.h>

void can_on_packet_received(uint8_t src,const uint8_t *data,uint16_t len)
{
    printf("\r\n[CAN-RX]SRC:0x%02X,LEN:%d,DATA:",src,len);
    for(int i=0;i<len;i++)
    {
        printf("%02X",data[i]);
    }
    printf("\r\n");
}

void can_on_packet_heartbeat(uint8_t src,const uint8_t *data,uint8_t dlc)
{

}

void can_on_packet_result(uint8_t dst,uint8_t pkt_seq,uint8_t status)
{
    if(status!=CAN_ACK_OK)
    {
        printf("[CAN-LOST]DST:0x%02X,SEQ:%d\r\n",dst,pkt_seq);
    }
}

void app_can_task(void)
{
    static uint32_t last=0;
    static uint8_t done=0;
    uint32_t now=can_port_get_tick();
    if(now-last>1000)
    {
        last=now;
        done=0;
    }
    if(done)return;
    if(can_core_tx_busy(&g_can_node))return;
    done=1;
    uint8_t status=0x01;
    can_core_send_packet(&g_can_node,CAN_ADDR_BCAST,CAN_TYPE_HEARTBEAT,&status,1);
}