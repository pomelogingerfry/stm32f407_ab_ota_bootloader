#include "app_adc.h"
#include "app_log.h"
#include "main.h"
#include "stm32f4xx_ll_adc.h"
#include <string.h>

#define ADC_EXPECT_RATE_HZ     1000U
#define ADC_RATE_TOL_PCT       15U
#define ADC_RATE_LO            (ADC_EXPECT_RATE_HZ * (100U - ADC_RATE_TOL_PCT) / 100U)
#define ADC_RATE_HI            (ADC_EXPECT_RATE_HZ * (100U + ADC_RATE_TOL_PCT) / 100U)
#define ADC_ALARM_TRIG_CNT     3U
#define ADC_ALARM_CLEAR_CNT    3U

uint16_t adcDmaBuf[ADC_BUF_SAMPLES * ADC_CH_NUM];

osSemaphoreId_t adcSemHandle;

static const osSemaphoreAttr_t adcSem_attributes = {
  .name = "adcSem"
};

AdcStat_t adcStat;

AdcRateMon_t adcRateMon;

void Adc_Init(void)
{
    adcSemHandle = osSemaphoreNew(4, 0, &adcSem_attributes);
}

uint8_t AdcRate_Check(uint32_t rate)
{
    AdcRateState_t now;
    uint8_t alarmEvent = 0;

    adcRateMon.lastRate = rate;

    if(rate < ADC_RATE_LO)
    {
        now = ADC_STATE_LOW;
    }
    else if(rate > ADC_RATE_HI)
    {
        now = ADC_STATE_HIGH;
    }
    else
    {
        now = ADC_STATE_OK;
    }

    if(now == ADC_STATE_OK)
    {
        adcRateMon.badCnt = 0;
        adcRateMon.goodCnt++;

        if(adcRateMon.state != ADC_STATE_OK &&
           adcRateMon.goodCnt >= ADC_ALARM_CLEAR_CNT)
        {
            Log_Printf("\r\n");
            Log_Printf("------------------------------------------\r\n");
            Log_Printf("|  [ADC] ALARM CLEARED                   |\r\n");
            Log_Printf("|  rate back to normal: %lu/s\r\n",
                (unsigned long)rate);
            Log_Printf("------------------------------------------\r\n");
            adcRateMon.state = ADC_STATE_OK;
            adcRateMon.goodCnt = 0;
            alarmEvent = 2;
        }
    }
    else
    {
        adcRateMon.goodCnt = 0;
        adcRateMon.badCnt++;

        if(adcRateMon.state == ADC_STATE_OK &&
           adcRateMon.badCnt >= ADC_ALARM_TRIG_CNT)
        {
            uint8_t rep;

            adcRateMon.state = now;
            adcRateMon.alarmCnt++;
            alarmEvent = 1;

            for(rep = 0; rep < 3; rep++)
            {
                Log_Printf("\r\n");
                Log_Printf("##########################################\r\n");
                Log_Printf("#  [ADC ALARM]  rate %s\r\n",
                    (now == ADC_STATE_LOW) ? "TOO LOW " : "TOO HIGH");
                Log_Printf("#  current: %lu/s   expect: %lu/s\r\n",
                    (unsigned long)rate,
                    (unsigned long)ADC_EXPECT_RATE_HZ);
                Log_Printf("#  valid range: %lu ~ %lu /s\r\n",
                    (unsigned long)ADC_RATE_LO,
                    (unsigned long)ADC_RATE_HI);
                Log_Printf("#  half=%lu full=%lu ovf=%lu\r\n",
                    (unsigned long)adcStat.halfCnt,
                    (unsigned long)adcStat.fullCnt,
                    (unsigned long)adcStat.overflowCnt);
                Log_Printf("##########################################\r\n");

                if(rep < 2)
                {
                    osDelay(50);
                }
            }
        }
        else if(adcRateMon.state != ADC_STATE_OK && adcRateMon.state != now)
        {
            adcRateMon.state = now;
        }
    }

    return alarmEvent;
}

void StartAdcTask(void *argument)
{
    (void)argument;

    uint32_t half = 0;
    uint32_t secTick = 0;
    uint32_t processed = 0;

    uint32_t sumTemp = 0;
    uint32_t sumVref = 0;
    uint32_t cntInHalf = 0;

    memset(&adcStat, 0, sizeof(adcStat));
    memset(&adcRateMon, 0, sizeof(adcRateMon));

    if(HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adcDmaBuf,
          (uint32_t)(sizeof(adcDmaBuf) / sizeof(adcDmaBuf[0]))) != HAL_OK)
    {
        Log_Printf("[ADC] start DMA FAILED\r\n");
        for(;;) { osDelay(1000); }
    }

    if(HAL_TIM_Base_Start(&htim3) != HAL_OK)
    {
        Log_Printf("[ADC] TIM3 start FAILED\r\n");
    }

    Log_Printf("[ADC] started, buf=%u samples, ch=%u\r\n",
        (unsigned)ADC_BUF_SAMPLES, (unsigned)ADC_CH_NUM);

    secTick = osKernelGetTickCount();

    for(;;)
    {
        uint32_t i;
        uint32_t halfIdx;

        if(osSemaphoreAcquire(adcSemHandle, 100U) == osOK)
        {
            halfIdx = half;
            half = (half + 1U) & 1U;

            for(i = 0; i < ADC_HALF_SAMPLES; i++)
            {
                uint32_t base = (halfIdx * ADC_HALF_SAMPLES + i) * ADC_CH_NUM;

                sumTemp += adcDmaBuf[base + 0];
                sumVref += adcDmaBuf[base + 1];
                cntInHalf++;
            }

            processed += ADC_HALF_SAMPLES;
        }

        {
            uint32_t now = osKernelGetTickCount();

            if((uint32_t)(now - secTick) >= 1000U)
            {
                if(cntInHalf > 0)
                {
                    uint32_t avgTempCode = sumTemp / cntInHalf;
                    uint32_t avgVrefCode = sumVref / cntInHalf;

                    adcStat.rawTemp = (uint16_t)avgTempCode;
                    adcStat.rawVref = (uint16_t)avgVrefCode;

                    if(avgVrefCode > 0)
                    {
                        uint32_t vrefCal = (uint32_t)(*(volatile uint16_t *)VREFINT_CAL_ADDR);

                        adcStat.vddaMv = ((float)VREFINT_CAL_VREF *
                                          (float)vrefCal) / (float)avgVrefCode;

                        {
                            float vsense = ((float)avgTempCode * adcStat.vddaMv) / 4096.0f;
                            adcStat.tempC = ((vsense - 760.0f) / 2.5f) + 25.0f;
                        }
                    }
                }

                adcStat.sampleCnt = processed;
                adcStat.avgTemp = adcStat.tempC;

                Log_Printf("[ADC] %lu/s temp=%.1fC vdda=%.0fmV raw[%u/%u] half=%lu full=%lu\r\n",
                    (unsigned long)processed,
                    adcStat.tempC,
                    adcStat.vddaMv,
                    (unsigned)adcStat.rawTemp,
                    (unsigned)adcStat.rawVref,
                    (unsigned long)adcStat.halfCnt,
                    (unsigned long)adcStat.fullCnt);

                AdcRate_Check(processed);

                processed = 0;
                sumTemp = 0;
                sumVref = 0;
                cntInHalf = 0;
                secTick += 1000U;

                if((uint32_t)(now - secTick) >= 1000U)
                {
                    secTick = now;
                }
            }
        }
    }
}