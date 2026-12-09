#ifndef __BOOT_FLAG_H
#define __BOOT_FLAG_H

#include <stdint.h>

#define OTA_FLAG_MAGIC 0x44554554

#define SLOT_A 0x00
#define SLOT_B 0x01
#define SLOT_NONE 0xFF

#define FLAG_STATE_IDLE 0
#define FLAG_STATE_TRIAL 1
#define FLAG_STATE_CONFIRMED 2
#define FLAG_STATE_OTA_PENDING 3

typedef struct __attribute__((packed))
{
    uint32_t magic;
    uint32_t seq;
    uint8_t active_slot;
    uint8_t pending_slot;
    uint16_t try_count;
    uint32_t fw_size;
    uint32_t fw_crc32;
    uint32_t state;
    uint32_t ota_req_id;
    uint32_t ota_req_tick;
    uint32_t flag_crc;
    uint8_t retry_count;
    uint8_t pad[3];
    uint32_t reserved[4];
} boot_flag_ts;

void BootFlag_Read(boot_flag_ts *flag);

void BootFlag_Write(boot_flag_ts *flag);

void BootFlag_SetOtaPending(uint32_t req_id,uint32_t fw_size,
    uint32_t fw_crc32,uint8_t want_slot);

void BootFlag_ClearOtaPending(void);

#endif