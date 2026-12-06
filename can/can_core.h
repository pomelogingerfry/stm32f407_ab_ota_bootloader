#ifndef __CAN_CORE_H
#define __CAN_CORE_H

#include <stdint.h>
#include <stdbool.h>
#include "can_protocol.h"

#define CAN_RB_SIZE 256
#define REASM_POOL_SIZE 2
#define REASM_TIMEOUT_MS 100
#define TX_PENDING_SIZE 2
#define TX_ACK_TIMEOUT_MS 50
#define TX_MAX_RETRY 3
#define TX_GUARD_MS 6
#define ACK_MAX_RETRY 3
#define PACKET_LEN_UNKNOWN 0xFFFF

typedef struct{
    uint32_t id;
    uint8_t dlc;
    uint8_t data[8];
}CanFrame_ts;

typedef struct{
    CanFrame_ts buf[CAN_RB_SIZE];
    volatile uint16_t head;
    volatile uint16_t tail;
}CanRingBuf_ts;

typedef struct{
    uint8_t active;
    uint8_t src;
    uint8_t pkt_seq;
    uint8_t total;
    uint32_t got;
    uint8_t frag_len[CAN_FRAG_MAX];
    uint16_t received;
    uint32_t last_tick;
    uint8_t buf[CAN_PACKET_MAX_LEN];
}CanReasm_ts;

typedef struct{
    uint8_t active;
    uint8_t pkt_seq;
    uint8_t dst;
    uint8_t type;
    uint16_t payload_len;
    uint8_t retry_cnt;
    uint32_t last_send_tick;
    uint8_t payload[CAN_PACKET_MAX_LEN];
}CanTxPending_ts;

typedef struct{
    CanRingBuf_ts rx_rb;
    CanReasm_ts reasm[REASM_POOL_SIZE];
    CanTxPending_ts tx_pending[TX_PENDING_SIZE];
    uint8_t local_addr;
    uint8_t pkt_seq_counter;
    uint32_t last_rx_tick;
    uint8_t ack_pending;
    uint8_t ack_retry;
    uint8_t ack_dst;
    uint8_t ack_pkt_seq;
    uint8_t ack_status;
    uint32_t ack_tick;
    uint32_t ack_id;
    uint8_t ack_data[8];
}CanNode_ts;

bool can_core_rb_push(CanNode_ts *node,const CanFrame_ts *f);

bool can_core_pop(CanNode_ts *node,CanFrame_ts *f);

void can_core_init(CanNode_ts *node,uint8_t local_addr);

void can_core_rx_poll(CanNode_ts *node);

void can_core_tx_poll(CanNode_ts *node);

uint8_t can_core_tx_busy(CanNode_ts *node);

int can_core_send_packet(CanNode_ts *node,uint8_t dst,uint8_t type,
const uint8_t *payload,uint16_t len);

int can_port_send(uint32_t ext_id,const uint8_t *data,uint8_t dlc);

void can_port_init(uint8_t local_addr);

uint32_t can_port_get_tick(void);

uint32_t can_port_error_state(void);

void can_on_packet_received(uint8_t src,const uint8_t *data,uint16_t len);
void can_on_packet_heartbeat(uint8_t src,const uint8_t *data,uint8_t dlc);
void can_on_packet_result(uint8_t dst,uint8_t pkt_seq,uint8_t status);
void can_on_ctrl_frame(uint32_t ext_id,const uint8_t *data,uint8_t dlc);
void can_on_ota_frame(uint32_t ext_id,const uint8_t *data,uint8_t dlc);

#endif