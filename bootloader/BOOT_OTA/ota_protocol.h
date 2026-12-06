#ifndef __OTA_PROTOCOL_H
#define __OTA_PROTOCOL_H
#include "stm32f4xx_hal.h"
#include "error_code.h"

#if defined(BOOTLOADER)
#define OTA_DEFAULT_CAN_ADDR 0x01U
#else
#define OTA_DEFAULT_CAN_ADDR 0x01U
#endif

#define OTA_BOOT_LEGACY_ADDR 0x00U

#define OTA_HEADER_0 0xAA
#define OTA_HEADER_1 0xBB
#define OTA_MAX_DATA_LEN 1024

#define OTA_CMD_START 0x01
#define OTA_CMD_DATA 0x02
#define OTA_CMD_END 0x03
#define OTA_CMD_ACK 0x04

#ifdef BOOT_OTA_TRANSPORT_CAN
#include "can_port.h"

#define OTA_CAN_PREFIX 0x1AUL
#define OTA_CAN_TYPE_DATA 0x03UL

#define OTA_CAN_FRAME_DLC 8
#define OTA_CAN_BYTES_PER_FRAME 6
#define OTA_CAN_FRAG_LAST_SEQ 0xFFFFU
#define OTA_CAN_PKT_BUF_LEN 1036
#define OTA_CAN_REASM_TIMEOUT_MS 300U

#define OTA_CAN_TYPE_CTRL 0x04
#define OTA_CAN_TYPE_BOOT_CTL 0x05

typedef struct
{
    uint8_t buf[OTA_CAN_PKT_BUF_LEN];
    uint16_t len;
    volatile uint16_t expect_seq;
    volatile uint8_t active;
    uint8_t done;
    uint8_t src;
    uint32_t last_tick;
} OtaCanCtx_ts;
#endif

typedef struct __attribute__((packed))
{
    uint8_t cmd;
    uint16_t seq;
    uint16_t len;
    uint8_t data[OTA_MAX_DATA_LEN];
}OTA_Packet_ts;

#define OTA_START_LEN_META 8

extern uint32_t ota_start_sp;
extern uint32_t ota_start_pc;

extern volatile uint8_t ota_rx_flag;
extern OTA_Packet_ts ota_packet;

uint16_t OTA_Protocol_Parse(uint8_t *buf,uint16_t size);
void OTA_Protocol_SendAck(uint16_t seq,uint8_t status);

void OTA_Transport_SendFrame(uint8_t cmd,uint16_t seq,
    const uint8_t *payload,uint16_t len);

void OTA_Transport_SendRaw(uint32_t ext_id,uint8_t type,
    const uint8_t *payload,uint16_t len);

void OTA_CanSendToHost(uint8_t type,const uint8_t *payload,uint16_t len);

#ifdef BOOT_OTA_TRANSPORT_CAN
void OTA_CanInit(uint8_t local_addr);
void OTA_CanPoll(void);
void OTA_CanResetRx(void);
void ota_can_rx_frame(uint8_t src,const uint8_t *data,uint8_t dlc);
#endif

#endif