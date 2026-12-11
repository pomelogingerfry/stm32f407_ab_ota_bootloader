#include "can_core.h"
#include <string.h>

void can_core_init(CanNode_ts *node,uint8_t local_addr)
{
    if(node==NULL)return;
    memset(node,0,sizeof(CanNode_ts));
    node->local_addr=local_addr;
    node->rx_rb.head=0;
    node->rx_rb.tail=0;
}

bool can_core_rb_push(CanNode_ts *node,const CanFrame_ts *f)
{
    uint16_t next=(node->rx_rb.head+1)&(CAN_RB_SIZE-1);
    if(next==node->rx_rb.tail)
    {
        return false;
    }
    node->rx_rb.buf[node->rx_rb.head]=*f;
    node->rx_rb.head=next;
    return true;
}

static bool rb_pop(CanRingBuf_ts *rb,CanFrame_ts *f)
{
    if(rb->tail==rb->head)
    {
        return false;
    }
    *f=rb->buf[rb->tail];
    rb->tail=(rb->tail+1)&(CAN_RB_SIZE-1);
    return true;
}

static int send_frames(CanNode_ts *node,uint8_t dst,uint8_t type,
    uint8_t pkt_seq,const uint8_t *payload,uint16_t len)
{
    uint32_t id=CAN_ID_PACK(node->local_addr,dst,type);
    uint8_t frame[8];

    if(len==0)
    {
        memset(frame,0,sizeof(frame));
        frame[0]=CAN_FRAG_HDR(0,0);
        frame[1]=pkt_seq;
        return can_port_send(id,frame,8);
    }
    if(len>CAN_PACKET_MAX_LEN)return -1;

    uint8_t total=(len+CAN_FRAG_SIZE-1)/CAN_FRAG_SIZE;
    for(uint8_t i=0;i<total;i++)
    {
        uint16_t offset=i*CAN_FRAG_SIZE;
        uint8_t clen=(len-offset)>CAN_FRAG_SIZE?CAN_FRAG_SIZE:(len-offset);
        memset(frame,0,sizeof(frame));
        frame[0]=CAN_FRAG_HDR(i,total);
        frame[1]=pkt_seq;
        frame[2]=clen;
        memcpy(&frame[3],payload+offset,clen);
        if(can_port_send(id,frame,8)!=0)return -2;
    }
    return 0;
}

static void tx_clear(CanNode_ts *node,CanTxPending_ts *p,uint8_t status)
{
    if(p->active && p->dst!=CAN_ADDR_HOST && p->type!=CAN_TYPE_HEARTBEAT)
    {
        can_on_packet_result(p->dst,p->pkt_seq,status);
    }
    p->active=0;
}

int can_core_send_packet(CanNode_ts *node,uint8_t dst,uint8_t type,
    const uint8_t *payload,uint16_t len)
{
    if(len>CAN_PACKET_MAX_LEN)return -1;

    if(dst==CAN_ADDR_HOST||type==CAN_TYPE_HEARTBEAT||len==0)
    {
        uint8_t seq=node->pkt_seq_counter++;
        return send_frames(node,dst,type,seq,payload,len);
    }

    CanTxPending_ts *p=NULL;
    for(int i=0;i<TX_PENDING_SIZE;i++)
    {
        if(!node->tx_pending[i].active)
        {
            p=&node->tx_pending[i];
            break;
        }
    }
    if(!p)return -3;

    p->pkt_seq=node->pkt_seq_counter++;
    p->dst=dst;
    p->type=type;
    p->payload_len=len;
    p->retry_cnt=0;
    p->last_send_tick=can_port_get_tick();
    p->active=1;
    memcpy(p->payload,payload,len);

    if(send_frames(node,dst,type,p->pkt_seq,payload,len)!=0)
    {
        tx_clear(node,p,CAN_ACK_RETRY);
        return -2;
    }
    return 0;
}

static void send_ack(CanNode_ts *node,uint8_t dst,uint8_t pkt_seq,uint8_t status)
{
    uint8_t data[8]={0};
    data[0]=pkt_seq;
    data[1]=status;
    uint32_t id=CAN_ID_PACK(node->local_addr,dst,CAN_TYPE_ACK);
    node->ack_pending=1;
    node->ack_retry=0;
    node->ack_dst=dst;
    node->ack_pkt_seq=pkt_seq;
    node->ack_status=status;
    node->ack_tick=can_port_get_tick();
    node->ack_id=id;
    memcpy(node->ack_data,data,8);
}

static void ack_flush(CanNode_ts *node)
{
    if(!node->ack_pending)return;
    if(can_port_send(node->ack_id,node->ack_data,8)==0)
    {
        node->ack_pending=0;
        node->ack_retry=0;
        return;
    }
    node->ack_retry++;
    node->ack_tick=can_port_get_tick();
    if(node->ack_retry>ACK_MAX_RETRY)
    {
        node->ack_pending=0;
        node->ack_retry=0;
    }
}

static void handle_ack(CanNode_ts *node,CanFrame_ts *f)
{
    if(f->dlc<2)return;
    uint8_t pkt_seq=f->data[0];
    uint8_t status=f->data[1];
    for(int i=0;i<TX_PENDING_SIZE;i++)
    {
        CanTxPending_ts *p=&node->tx_pending[i];
        if(p->active && p->pkt_seq==pkt_seq)
        {
            if(status==CAN_ACK_OK)
            {
                tx_clear(node,p,CAN_ACK_OK);
            }else{
                p->last_send_tick=can_port_get_tick()-TX_ACK_TIMEOUT_MS;
            }
            return;
        }
    }
}

static void handle_data(CanNode_ts *node,CanFrame_ts *f)
{
    uint8_t src=CAN_ID_GET_SRC(f->id);
    uint8_t dst=CAN_ID_GET_DST(f->id);
    if(dst!=node->local_addr && dst!=CAN_ADDR_BCAST)return;
    if(f->dlc<CAN_FRAG_HDR_LEN)return;

    uint8_t seq=CAN_FRAG_GET_SEQ(f->data[0]);
    uint8_t total=CAN_FRAG_GET_TOTAL(f->data[0]);
    uint8_t pkt_seq=f->data[1];
    uint8_t clen=f->data[2];

    if(total==0||total>CAN_FRAG_MAX||seq>=total)return;
    if(clen>CAN_FRAG_SIZE||clen==0||(CAN_FRAG_HDR_LEN+clen)>f->dlc)return;

    CanReasm_ts *ra=NULL;
    for(int i=0;i<REASM_POOL_SIZE;i++)
    {
        if(node->reasm[i].active && node->reasm[i].src==src && node->reasm[i].pkt_seq==pkt_seq)
        {
            ra=&node->reasm[i];
            break;
        }
    }
    if(!ra && seq==0)
    {
        for(int i=0;i<REASM_POOL_SIZE;i++)
        {
            if(!node->reasm[i].active)
            {
                ra=&node->reasm[i];
                ra->active=1;
                ra->src=src;
                ra->pkt_seq=pkt_seq;
                ra->total=total;
                ra->received=0;
                ra->got=0;
                break;
            }
        }
    }
    if(!ra)return;

    if(ra->total!=total)
    {
        ra->total=total;
        ra->received=0;
        ra->got=0;
    }

    if(ra->got&(1u<<seq))
    {
        ra->last_tick=can_port_get_tick();
        if(ra->received>=PACKET_LEN_UNKNOWN)return;
    }
    else
    {
        ra->got|=1u<<seq;
    }

    uint16_t off=(uint16_t)seq*CAN_FRAG_SIZE;
    if(off+clen>(uint16_t)CAN_PACKET_MAX_LEN)return;

    memcpy(&ra->buf[off],&f->data[CAN_FRAG_HDR_LEN],clen);
    ra->frag_len[seq]=clen;
    ra->last_tick=can_port_get_tick();

    uint32_t need_mask=(1u<<total)-1u;
    if((ra->got&need_mask)!=need_mask)
    {
        return;
    }

    uint16_t len=0;
    for(uint8_t i=0;i<total;i++)
    {
        len=(uint16_t)(len+ra->frag_len[i]);
    }
    ra->received=len;
    ra->active=0;

    if(dst!=CAN_ADDR_HOST)send_ack(node,src,pkt_seq,CAN_ACK_OK);
    ack_flush(node);
    can_on_packet_received(src,ra->buf,ra->received);
}

bool can_core_pop(CanNode_ts *node,CanFrame_ts *f)
{
    return rb_pop(&node->rx_rb,f);
}

void can_core_rx_poll(CanNode_ts *node)
{
    CanFrame_ts f;
    while(rb_pop(&node->rx_rb,&f))
    {
        node->last_rx_tick=can_port_get_tick();
        uint8_t type=CAN_ID_GET_TYPE(f.id);

        if(((f.id>>24)&0xFF)==CAN_ID_OTA_PREFIX)
        {
            can_on_ota_frame(f.id,f.data,f.dlc);
            continue;
        }

        if(type==CAN_TYPE_DATA)handle_data(node,&f);
        else if(type==CAN_TYPE_ACK)handle_ack(node,&f);
        else if(type==CAN_TYPE_HEARTBEAT)
        {can_on_packet_heartbeat(CAN_ID_GET_SRC(f.id),f.data,f.dlc);}
        else if(type==CAN_TYPE_CTRL)
        {
            uint8_t cmd_data[4];

            if(f.dlc >= 4)
            {
                cmd_data[0] = f.data[2];
                cmd_data[1] = f.data[3];
                can_on_packet_received(CAN_ID_GET_SRC(f.id), cmd_data, 2);
            }
        }
    }

    uint32_t now=can_port_get_tick();
    for(int i=0;i<REASM_POOL_SIZE;i++)
    {
        if(node->reasm[i].active && (now-node->reasm[i].last_tick)>REASM_TIMEOUT_MS)
        {
            send_ack(node,node->reasm[i].src,node->reasm[i].pkt_seq,CAN_ACK_RETRY);
            node->reasm[i].active=0;
        }
    }
}

void can_core_tx_poll(CanNode_ts *node)
{
    uint32_t now=can_port_get_tick();
    ack_flush(node);
    for(int i=0;i<TX_PENDING_SIZE;i++)
    {
        CanTxPending_ts *p=&node->tx_pending[i];
        if(!p->active||now-p->last_send_tick<TX_ACK_TIMEOUT_MS)
        {
            continue;
        }
        p->retry_cnt++;
        if(p->retry_cnt>TX_MAX_RETRY)
        {
            tx_clear(node,p,CAN_ACK_RETRY);
            continue;
        }
        p->last_send_tick=can_port_get_tick();
        send_frames(node,p->dst,p->type,p->pkt_seq,p->payload,p->payload_len);
    }
}

uint8_t can_core_tx_busy(CanNode_ts *node)
{
    for(int i=0;i<TX_PENDING_SIZE;i++)
    {
        if(node->tx_pending[i].active)return 1;
    }
    return 0;
}