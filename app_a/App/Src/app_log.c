#include "app_log.h"
#include "main.h"
#include <stdio.h>
#include <stdarg.h>

osMutexId_t logMutexHandle;

static const osMutexAttr_t logMutex_attributes = {
  .name = "logMutex",
  .attr_bits = osMutexPrioInherit
};

int fputc(int ch, FILE *f)
{
    HAL_UART_Transmit(&huart3, (uint8_t *)&ch, 1, 10);
    return ch;
}

void Log_Init(void)
{
    logMutexHandle = osMutexNew(&logMutex_attributes);
}

void Log_PrintfNolock(const char *fmt, ...)
{
    static char buf[128];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if(n > 0)
    {
        if(n > (int)sizeof(buf) - 1)
        {
            n = (int)sizeof(buf) - 1;
        }
        HAL_UART_Transmit(&huart3, (uint8_t *)buf, (uint16_t)n, 200);
    }
}

void Log_Printf(const char *fmt, ...)
{
    static char buf[128];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if(n > 0)
    {
        if(n > (int)sizeof(buf) - 1)
        {
            n = (int)sizeof(buf) - 1;
        }

        if(logMutexHandle != NULL)
        {
            osMutexAcquire(logMutexHandle, osWaitForever);
        }

        HAL_UART_Transmit(&huart3, (uint8_t *)buf, (uint16_t)n, 200);

        if(logMutexHandle != NULL)
        {
            osMutexRelease(logMutexHandle);
        }
    }
}

void Log_RawNolock(const char *s, uint16_t len)
{
    if(s != NULL && len > 0)
    {
        HAL_UART_Transmit(&huart3, (uint8_t *)s, len, 500);
    }
}

void Log_Raw(const char *s, uint16_t len)
{
    if(s == NULL || len == 0)
    {
        return;
    }

    if(logMutexHandle != NULL)
    {
        osMutexAcquire(logMutexHandle, osWaitForever);
    }

    HAL_UART_Transmit(&huart3, (uint8_t *)s, len, 500);

    if(logMutexHandle != NULL)
    {
        osMutexRelease(logMutexHandle);
    }
}