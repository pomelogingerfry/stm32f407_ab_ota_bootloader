#ifndef __APP_CMD_H
#define __APP_CMD_H

#include <stdint.h>
#include "cmsis_os2.h"

typedef enum
{
  CMD_NONE = 0,
  CMD_FLASH_ERASE = 1,
  CMD_FLASH_WRITE = 2,
  CMD_FLASH_SELFTEST = 3
} CmdType_t;

typedef struct
{
  CmdType_t type;
  uint32_t param0;
  uint32_t param1;
} CmdMsg_t;

extern osMessageQueueId_t cmdQueueHandle;

void Cmd_Init(void);

void otarx_notify(const uint8_t *data, uint16_t len);

#endif