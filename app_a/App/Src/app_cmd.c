#include "app_cmd.h"
#include "app_log.h"

osMessageQueueId_t cmdQueueHandle;

static const osMessageQueueAttr_t cmdQueue_attributes = {
  .name = "cmdQueue"
};

void Cmd_Init(void)
{
    cmdQueueHandle = osMessageQueueNew(8, sizeof(CmdMsg_t), &cmdQueue_attributes);
}

void otarx_notify(const uint8_t *data, uint16_t len)
{
    CmdMsg_t cmd;

    if(data == NULL || len < 1 || cmdQueueHandle == NULL)
    {
        return;
    }

    cmd.type = CMD_NONE;
    cmd.param0 = 0;
    cmd.param1 = 0;

    if(data[0] == 0x01)
    {
        cmd.type = CMD_FLASH_ERASE;
        cmd.param0 = (len >= 2) ? (uint32_t)data[1] : 2000000UL;
    }
    else if(data[0] == 0x02)
    {
        cmd.type = CMD_FLASH_SELFTEST;
        cmd.param0 = (len >= 2) ? (uint32_t)data[1] : 5UL;
    }

    if(cmd.type == CMD_NONE)
    {
        return;
    }

    if(osMessageQueuePut(cmdQueueHandle, &cmd, 0, 0) != osOK)
    {
        Log_Printf("[CAN] queue full, cmd %d dropped\r\n", (int)cmd.type);
    }
    else
    {
        Log_Printf("[CAN] cmd %d queued, param=%lu\r\n",
            (int)cmd.type, (unsigned long)cmd.param0);
    }
}