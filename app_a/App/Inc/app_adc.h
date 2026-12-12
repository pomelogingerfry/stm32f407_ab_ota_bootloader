#ifndef __APP_ADC_H
#define __APP_ADC_H

#include <stdint.h>
#include "cmsis_os2.h"
#include "main.h"

extern ADC_HandleTypeDef hadc1;
extern TIM_HandleTypeDef htim3;

#define ADC_CH_NUM        2
#define ADC_HALF_SAMPLES  64
#define ADC_BUF_SAMPLES   (ADC_HALF_SAMPLES * 2)

extern uint16_t adcDmaBuf[ADC_BUF_SAMPLES * ADC_CH_NUM];
extern osSemaphoreId_t adcSemHandle;

typedef struct
{
  uint32_t sampleCnt;
  uint32_t halfCnt;
  uint32_t fullCnt;
  uint32_t overflowCnt;
  uint16_t rawTemp;
  uint16_t rawVref;
  float tempC;
  float vddaMv;
  float avgTemp;
} AdcStat_t;

typedef enum
{
  ADC_STATE_OK = 0,
  ADC_STATE_LOW = 1,
  ADC_STATE_HIGH = 2
} AdcRateState_t;

typedef struct
{
  AdcRateState_t state;
  uint32_t badCnt;
  uint32_t goodCnt;
  uint32_t alarmCnt;
  uint32_t lastRate;
} AdcRateMon_t;

extern AdcStat_t adcStat;
extern AdcRateMon_t adcRateMon;

void Adc_Init(void);

uint8_t AdcRate_Check(uint32_t rate);

void StartAdcTask(void *argument);

#endif