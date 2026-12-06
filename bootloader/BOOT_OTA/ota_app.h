#ifndef __OTA_APP_H
#define __OTA_APP_H

#include "stm32f4xx_hal.h"

void OTA_AppInit(void);

void OTA_AppTask(void);

uint8_t OTA_AppBusy(void);

void OTA_AppConfirm(void);

#endif