#ifndef __APP_LOG_H
#define __APP_LOG_H

#include <stdint.h>
#include "cmsis_os2.h"
#include "main.h"

extern UART_HandleTypeDef huart3;

extern osMutexId_t logMutexHandle;

void Log_Init(void);

void Log_Printf(const char *fmt, ...);

void Log_PrintfNolock(const char *fmt, ...);

void Log_Raw(const char *s, uint16_t len);

void Log_RawNolock(const char *s, uint16_t len);

#endif