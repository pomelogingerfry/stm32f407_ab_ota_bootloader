#ifndef __STATE_MACHINE_H
#define __STATE_MACHINE_H

#include "stm32f4xx_hal.h"

void StateMachine_Init(void);

void StateMachine_Run(void);

void StateMachine_OneFrameReceived(void);

uint8_t StateMachine_IsIdle(void);

void StateMachine_AbortWithStatus(uint8_t status);

#ifdef BOOT_OTA_TRANSPORT_CAN
void StateMachine_SendProgress(void);
void StateMachine_BootCtlPoll(void);
void StateMachine_RequestUpgrade(uint32_t req_id,uint32_t fw_size,uint32_t fw_crc32);
#endif

#endif