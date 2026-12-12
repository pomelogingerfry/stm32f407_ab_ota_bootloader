/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "cmsis_os.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
UART_HandleTypeDef huart3;
#include "task.h"
#include "stm32f4xx_ll_adc.h"
#include "flash_partition.h"
#include "hardfault_capture.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "can_port.h"
#include "can_handler.h"
#include "ota_app.h"
#include "app_log.h"
#include "app_adc.h"
#include "app_cmd.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
ADC_HandleTypeDef hadc1;
DMA_HandleTypeDef hdma_adc1;

CAN_HandleTypeDef hcan1;

TIM_HandleTypeDef htim3;

UART_HandleTypeDef huart3;

/* Definitions for defaultTask */
osThreadId_t defaultTaskHandle;
const osThreadAttr_t defaultTask_attributes = {
  .name = "defaultTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for canRxTask */
osThreadId_t canRxTaskHandle;
const osThreadAttr_t canRxTask_attributes = {
  .name = "canRxTask",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityHigh,
};
/* Definitions for monitorTask */
osThreadId_t monitorTaskHandle;
const osThreadAttr_t monitorTask_attributes = {
  .name = "monitorTask",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityAboveNormal,
};
/* Definitions for flashTask */
osThreadId_t flashTaskHandle;
const osThreadAttr_t flashTask_attributes = {
  .name = "flashTask",
  .stack_size = 512 * 4,
  .priority = (osPriority_t) osPriorityBelowNormal,
};
/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_USART3_UART_Init(void);
static void MX_CAN1_Init(void);
static void MX_ADC1_Init(void);
static void MX_TIM3_Init(void);
void StartDefaultTask(void *argument);
void StartCanRxTask(void *argument);
void StartMonitorTask(void *argument);
void StartFlashTask(void *argument);

/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */
#if defined(APP_SLOT_B)
  SCB->VTOR = 0x08080000;
#else
  SCB->VTOR = 0x08040000;
#endif
  __DSB();
  __ISB();
  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */
  __enable_irq();

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_USART3_UART_Init();
  MX_CAN1_Init();
  MX_ADC1_Init();
  MX_TIM3_Init();
  /* USER CODE BEGIN 2 */
  OTA_AppInit();
printf("\r\n=== APP Started Successfully! ===\r\n");
printf("\r\n===CAN RECEIVER READY===\r\n");
  /* USER CODE END 2 */

  /* Init scheduler */
  osKernelInitialize();

  /* USER CODE BEGIN RTOS_MUTEX */
  Log_Init();
  if(logMutexHandle == NULL)
  {
    printf("[APP]logMutex create FAILED\r\n");
  }
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  Adc_Init();
  if(adcSemHandle == NULL)
  {
    printf("[APP]adcSem create FAILED\r\n");
  }
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  Cmd_Init();
  if(cmdQueueHandle == NULL)
  {
    printf("[APP]cmdQueue create FAILED\r\n");
  }
  else
  {
    printf("[APP]cmdQueue create OK\r\n");
  }
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of defaultTask */
  defaultTaskHandle = osThreadNew(StartDefaultTask, NULL, &defaultTask_attributes);

  /* creation of canRxTask */
  canRxTaskHandle = osThreadNew(StartCanRxTask, NULL, &canRxTask_attributes);

  /* creation of monitorTask */
  monitorTaskHandle = osThreadNew(StartMonitorTask, NULL, &monitorTask_attributes);

  /* creation of flashTask */
  flashTaskHandle = osThreadNew(StartFlashTask, NULL, &flashTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  {
    static const osThreadAttr_t adcTask_attributes = {
      .name = "adcTask",
      .stack_size = 512 * 4,
      .priority = (osPriority_t) osPriorityAboveNormal,
    };

    if(osThreadNew(StartAdcTask, NULL, &adcTask_attributes) == NULL)
    {
      printf("[APP]adcTask create FAILED\r\n");
    }
  }
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

  /* Start scheduler */
  osKernelStart();

  /* We should never get here as control is now taken by the scheduler */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
		
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    can_core_rx_poll(&g_can_node);
    can_core_tx_poll(&g_can_node);
    can_port_health_monitor();
    OTA_AppTask();


  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 16;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief ADC1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_ADC1_Init(void)
{

  /* USER CODE BEGIN ADC1_Init 0 */

  /* USER CODE END ADC1_Init 0 */

  ADC_ChannelConfTypeDef sConfig = {0};

  /* USER CODE BEGIN ADC1_Init 1 */

  /* USER CODE END ADC1_Init 1 */

  /** Configure the global features of the ADC (Clock, Resolution, Data Alignment and number of conversion)
  */
  hadc1.Instance = ADC1;
  hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
  hadc1.Init.Resolution = ADC_RESOLUTION_12B;
  hadc1.Init.ScanConvMode = ENABLE;
  hadc1.Init.ContinuousConvMode = DISABLE;
  hadc1.Init.DiscontinuousConvMode = DISABLE;
  hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_RISING;
  hadc1.Init.ExternalTrigConv = ADC_EXTERNALTRIGCONV_T3_TRGO;
  hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
  hadc1.Init.NbrOfConversion = 2;
  hadc1.Init.DMAContinuousRequests = ENABLE;
  hadc1.Init.EOCSelection = ADC_EOC_SEQ_CONV;
  if (HAL_ADC_Init(&hadc1) != HAL_OK)
  {
    Error_Handler();
  }

  sConfig.Channel = ADC_CHANNEL_TEMPSENSOR;
  sConfig.Rank = 1;
  sConfig.SamplingTime = ADC_SAMPLETIME_480CYCLES;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }

  sConfig.Channel = ADC_CHANNEL_VREFINT;
  sConfig.Rank = 2;
  sConfig.SamplingTime = ADC_SAMPLETIME_480CYCLES;
  if (HAL_ADC_ConfigChannel(&hadc1, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }

  /* USER CODE BEGIN ADC1_Init 2 */

  /* USER CODE END ADC1_Init 2 */

}

/**
  * @brief CAN1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_CAN1_Init(void)
{

  /* USER CODE BEGIN CAN1_Init 0 */

  /* USER CODE END CAN1_Init 0 */

  /* USER CODE BEGIN CAN1_Init 1 */

  /* USER CODE END CAN1_Init 1 */
  hcan1.Instance = CAN1;
  hcan1.Init.Prescaler = 4;
  hcan1.Init.Mode = CAN_MODE_NORMAL;
  hcan1.Init.SyncJumpWidth = CAN_SJW_1TQ;
  hcan1.Init.TimeSeg1 = CAN_BS1_16TQ;
  hcan1.Init.TimeSeg2 = CAN_BS2_4TQ;
  hcan1.Init.TimeTriggeredMode = DISABLE;
  hcan1.Init.AutoBusOff = DISABLE;
  hcan1.Init.AutoWakeUp = DISABLE;
  hcan1.Init.AutoRetransmission = DISABLE;
  hcan1.Init.ReceiveFifoLocked = DISABLE;
  hcan1.Init.TransmitFifoPriority = DISABLE;
  if (HAL_CAN_Init(&hcan1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN CAN1_Init 2 */

  /* USER CODE END CAN1_Init 2 */

}

/**
  * @brief TIM3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM3_Init(void)
{

  /* USER CODE BEGIN TIM3_Init 0 */

  /* USER CODE END TIM3_Init 0 */

  TIM_ClockConfigTypeDef sClockSourceConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM3_Init 1 */

  /* USER CODE END TIM3_Init 1 */
  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 83;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 999;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }
  sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
  if (HAL_TIM_ConfigClockSource(&htim3, &sClockSourceConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_UPDATE;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM3_Init 2 */

  /* USER CODE END TIM3_Init 2 */

}

/**
  * @brief USART3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART3_UART_Init(void)
{

  /* USER CODE BEGIN USART3_Init 0 */

  /* USER CODE END USART3_Init 0 */

  /* USER CODE BEGIN USART3_Init 1 */

  /* USER CODE END USART3_Init 1 */
  huart3.Instance = USART3;
  huart3.Init.BaudRate = 115200;
  huart3.Init.WordLength = UART_WORDLENGTH_8B;
  huart3.Init.StopBits = UART_STOPBITS_1;
  huart3.Init.Parity = UART_PARITY_NONE;
  huart3.Init.Mode = UART_MODE_TX_RX;
  huart3.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart3.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart3) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART3_Init 2 */

  /* USER CODE END USART3_Init 2 */

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMA2_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA2_Stream0_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(DMA2_Stream0_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc)
{
  if(hadc->Instance == ADC1)
  {
    adcStat.halfCnt++;
    if(adcSemHandle != NULL)
    {
      osSemaphoreRelease(adcSemHandle);
    }
  }
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
  if(hadc->Instance == ADC1)
  {
    adcStat.fullCnt++;
    if(adcSemHandle != NULL)
    {
      osSemaphoreRelease(adcSemHandle);
    }
  }
}

void HAL_ADC_ErrorCallback(ADC_HandleTypeDef *hadc)
{
  if(hadc->Instance == ADC1)
  {
    adcStat.overflowCnt++;
  }
}

/* USER CODE END 4 */

void vAssertFailed(const char *pcFile, unsigned long ulLine)
{
  uint16_t n = 0;

  __disable_irq();

  HAL_UART_Transmit(&huart3, (uint8_t *)"\r\n", 2, 100);
  HAL_UART_Transmit(&huart3, (uint8_t *)"@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@\r\n", 44, 100);
  HAL_UART_Transmit(&huart3, (uint8_t *)"@  FreeRTOS ASSERT FAILED\r\n", 29, 100);
  HAL_UART_Transmit(&huart3, (uint8_t *)"@  file: ", 9, 100);

  if(pcFile != NULL)
  {
    const char *base = pcFile;
    const char *p;

    for(p = pcFile; *p != 0; p++)
    {
      if(*p == '/' || *p == '\\')
      {
        base = p + 1;
      }
    }

    while(base[n] != 0 && n < 32)
    {
      n++;
    }
    HAL_UART_Transmit(&huart3, (uint8_t *)base, n, 100);
  }

  HAL_UART_Transmit(&huart3, (uint8_t *)"\r\n@  line: ", 12, 100);

  {
    char numBuf[12];
    uint8_t idx = 0;
    unsigned long v = ulLine;

    if(v == 0)
    {
      numBuf[idx++] = '0';
    }
    else
    {
      char tmp[12];
      uint8_t k = 0;

      while(v > 0 && k < 11)
      {
        tmp[k++] = (char)('0' + (v % 10));
        v /= 10;
      }
      while(k > 0)
      {
        numBuf[idx++] = tmp[--k];
      }
    }

    HAL_UART_Transmit(&huart3, (uint8_t *)numBuf, idx, 100);
  }

  HAL_UART_Transmit(&huart3, (uint8_t *)"\r\n@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@@\r\n", 44, 100);
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
  (void)xTask;

  __disable_irq();

  HAL_UART_Transmit(&huart3, (uint8_t *)"\r\n", 2, 100);
  HAL_UART_Transmit(&huart3, (uint8_t *)"******************************************\r\n", 44, 100);
  HAL_UART_Transmit(&huart3, (uint8_t *)"*  FATAL: STACK OVERFLOW  *\r\n", 31, 100);
  HAL_UART_Transmit(&huart3, (uint8_t *)"*  task: ", 9, 100);

  if(pcTaskName != NULL)
  {
    uint16_t n = 0;
    while(pcTaskName[n] != 0 && n < 16)
    {
      n++;
    }
    HAL_UART_Transmit(&huart3, (uint8_t *)pcTaskName, n, 100);
  }

  HAL_UART_Transmit(&huart3, (uint8_t *)"\r\n", 2, 100);
  HAL_UART_Transmit(&huart3, (uint8_t *)"******************************************\r\n", 44, 100);

  while(1);
}

void vApplicationMallocFailedHook(void)
{
  __disable_irq();

  HAL_UART_Transmit(&huart3, (uint8_t *)"\r\n", 2, 100);
  HAL_UART_Transmit(&huart3, (uint8_t *)"******************************************\r\n", 44, 100);
  HAL_UART_Transmit(&huart3, (uint8_t *)"*  FATAL: HEAP MALLOC FAILED  *\r\n", 34, 100);
  HAL_UART_Transmit(&huart3, (uint8_t *)"*  increase configTOTAL_HEAP_SIZE\r\n", 37, 100);
  HAL_UART_Transmit(&huart3, (uint8_t *)"******************************************\r\n", 44, 100);

  while(1);
}

/* USER CODE BEGIN Header_StartDefaultTask */
/**
  * @brief  Function implementing the defaultTask thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartDefaultTask */
void StartDefaultTask(void *argument)
{
  /* USER CODE BEGIN 5 */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END 5 */
}

/* USER CODE BEGIN Header_StartCanRxTask */
/**
* @brief Function implementing the CanRxTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartCanRxTask */
void StartCanRxTask(void *argument)
{
  /* USER CODE BEGIN StartCanRxTask */
  uint32_t loops = 0;
  uint32_t last_print = HAL_GetTick();

  for(;;)
  {
    can_core_rx_poll(&g_can_node);
    can_core_tx_poll(&g_can_node);
    can_port_health_monitor();

    loops++;

    if((uint32_t)(HAL_GetTick() - last_print) >= 1000U)
    {
      Log_Printf("[TASK] canRx=%u/s  queue=%u\r\n",
          (unsigned)loops,
          (unsigned)osMessageQueueGetCount(cmdQueueHandle));
      loops = 0;
      last_print = HAL_GetTick();
    }

    osDelay(1);
  }
  /* USER CODE END StartCanRxTask */
}

/* USER CODE BEGIN Header_StartMonitorTask */
/**
* @brief Function implementing the MonitorTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartMonitorTask */
void StartMonitorTask(void *argument)
{
  /* USER CODE BEGIN StartMonitorTask */
  static char listBuf[512];
  uint32_t secCnt = 0;
  uint32_t nextTick = osKernelGetTickCount();

  for(;;)
  {
    secCnt++;

    vTaskList(listBuf);

    if(logMutexHandle != NULL)
    {
      osMutexAcquire(logMutexHandle, osWaitForever);
    }

    Log_PrintfNolock("\r\n===== [MON] t=%lu s =====\r\n", (unsigned long)secCnt);
    Log_PrintfNolock("Task\t\tState\tPrio\tStackLeft\tNum\r\n");
    Log_RawNolock(listBuf, (uint16_t)strlen(listBuf));
    Log_PrintfNolock("FreeHeap: %u  MinFreeHeap: %u\r\n",
        (unsigned)xPortGetFreeHeapSize(),
        (unsigned)xPortGetMinimumEverFreeHeapSize());
    Log_PrintfNolock("ADC: %lu/s  state=%s  alarms=%lu\r\n",
        (unsigned long)adcRateMon.lastRate,
        (adcRateMon.state == ADC_STATE_OK) ? "OK" :
        ((adcRateMon.state == ADC_STATE_LOW) ? "LOW" : "HIGH"),
        (unsigned long)adcRateMon.alarmCnt);

    if(logMutexHandle != NULL)
    {
      osMutexRelease(logMutexHandle);
    }

    nextTick += 1000U;

    if(osDelayUntil(nextTick) != osOK)
    {
      nextTick = osKernelGetTickCount();
    }
  }
  /* USER CODE END StartMonitorTask */
}

/* USER CODE BEGIN Header_StartFlashTask */
/**
* @brief Function implementing the FlashTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartFlashTask */
void StartFlashTask(void *argument)
{
  /* USER CODE BEGIN StartFlashTask */
  CmdMsg_t cmd;
  uint32_t t0, t1;

  for(;;)
  {
    if(osMessageQueueGet(cmdQueueHandle, &cmd, NULL, osWaitForever) != osOK)
    {
      continue;
    }

    t0 = HAL_GetTick();

    switch(cmd.type)
    {
      case CMD_FLASH_ERASE:
      {
        volatile uint32_t busy = 0;
        uint32_t i;

        Log_Printf("[FLASH] ERASE start slot=%lu\r\n", (unsigned long)cmd.param0);

        for(i = 0; i < cmd.param0; i++)
        {
          busy += i;
        }

        t1 = HAL_GetTick();
        Log_Printf("[FLASH] ERASE done, cost=%lu ms\r\n", (unsigned long)(t1 - t0));
        break;
      }

      case CMD_FLASH_WRITE:
      {
        Log_Printf("[FLASH] WRITE addr=0x%08lX len=%lu\r\n",
            (unsigned long)cmd.param0, (unsigned long)cmd.param1);
        break;
      }

      case CMD_FLASH_SELFTEST:
      {
        osDelay(cmd.param0 * 100U);
        t1 = HAL_GetTick();
        Log_Printf("[FLASH] SELFTEST done, cost=%lu ms\r\n", (unsigned long)(t1 - t0));
        break;
      }

      default:
        Log_Printf("[FLASH] unknown cmd %d\r\n", (int)cmd.type);
        break;
    }
  }
  /* USER CODE END StartFlashTask */
}


/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM7 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM7)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @note   Error_Handler is implemented in hardfault_capture.c
  * @retval None
  */
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
