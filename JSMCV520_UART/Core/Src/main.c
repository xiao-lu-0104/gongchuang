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
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "dbg.h"
#include "reader_uart.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define STATUS_LED_PORT        GPIOC
#define STATUS_LED_PIN         GPIO_PIN_13
#define STATUS_LED_HALF_MS     250u
#define LOG_BYTES_PER_LINE     24u
#define LOG_IDLE_GAP_MS        20u
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
static const uint32_t readerBauds[] = {
  1200u, 2400u, 4800u, 9600u, 19200u, 38400u, 57600u, 115200u, 230400u
};

static volatile bool statusLedReady;
static uint8_t logBytes[LOG_BYTES_PER_LINE];
static uint8_t logLength;
static uint32_t logFirstTick;
static uint32_t logLastTick;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static void StatusLed_Init(void)
{
  GPIO_InitTypeDef gpio = {0};

  __HAL_RCC_GPIOC_CLK_ENABLE();
  HAL_GPIO_WritePin(STATUS_LED_PORT, STATUS_LED_PIN, GPIO_PIN_RESET);
  gpio.Pin = STATUS_LED_PIN;
  gpio.Mode = GPIO_MODE_OUTPUT_PP;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(STATUS_LED_PORT, &gpio);
  statusLedReady = true;
}

void HAL_SYSTICK_Callback(void)
{
  static uint32_t elapsedMs;

  if (statusLedReady && (++elapsedMs >= STATUS_LED_HALF_MS))
  {
    elapsedMs = 0u;
    HAL_GPIO_TogglePin(STATUS_LED_PORT, STATUS_LED_PIN);
  }
}

static void Log_Flush(void)
{
  char ascii[LOG_BYTES_PER_LINE + 1u];
  uint8_t i;

  if (logLength == 0u)
  {
    return;
  }
  for (i = 0u; i < logLength; i++)
  {
    uint8_t c = logBytes[i];

    ascii[i] = ((c >= 0x20u) && (c <= 0x7Eu)) ? (char)c : '.';
  }
  ascii[logLength] = '\0';
  Dbg_Printf("[RX %lu ms @ %lu] ", (unsigned long)logFirstTick,
             (unsigned long)huart2.Init.BaudRate);
  Dbg_Hex(logBytes, logLength);
  Dbg_Printf(" |%s|\r\n", ascii);
  logLength = 0u;
}

static void Log_Task(void)
{
  ReaderUartByte byte;
  uint8_t i;

  for (i = 0u; (i < LOG_BYTES_PER_LINE) && ReaderUart_Read(&byte); i++)
  {
    if ((uint32_t)(byte.tick - logLastTick) >= LOG_IDLE_GAP_MS)
    {
      Log_Flush();
    }
    if (logLength == 0u)
    {
      logFirstTick = byte.tick;
    }
    logBytes[logLength++] = byte.value;
    logLastTick = byte.tick;
    if (logLength == LOG_BYTES_PER_LINE)
    {
      Log_Flush();
    }
  }
  if ((i < LOG_BYTES_PER_LINE) &&
      ((uint32_t)(HAL_GetTick() - logLastTick) >= LOG_IDLE_GAP_MS))
  {
    Log_Flush();
  }
}

static void Console_Help(void)
{
  Dbg_Write("Reader 8N1, receive only. Select reader baud by sending one key:\r\n"
            "1=1200  2=2400  3=4800  4=9600  5=19200\r\n"
            "6=38400  7=57600  8=115200  9=230400\r\n"
            "s=statistics  ?=help\r\n");
}

static void Console_Task(void)
{
  uint8_t key;

  if (HAL_UART_Receive(&huart1, &key, 1u, 0u) != HAL_OK)
  {
    return;
  }

  if ((key >= '1') && (key <= '9'))
  {
    Log_Flush();
    ReaderUart_SetBaud(readerBauds[key - '1']);
    Dbg_Printf("[CFG] reader=%lu 8N1, capture restarted\r\n",
               (unsigned long)huart2.Init.BaudRate);
  }
  else if ((key == 's') || (key == 'S'))
  {
    ReaderUartStats stats = ReaderUart_GetStats();

    Dbg_Printf("[STATS] reader=%lu bytes=%lu errors=%lu dropped=%lu\r\n",
               (unsigned long)huart2.Init.BaudRate, (unsigned long)stats.bytes,
               (unsigned long)stats.errors, (unsigned long)stats.dropped);
  }
  else if (key == '?')
  {
    Console_Help();
  }
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  /* USER CODE BEGIN 2 */
  StatusLed_Init();
  Dbg_Init(&huart1);
  ReaderUart_SetBaud(huart2.Init.BaudRate);
  Dbg_Write("\r\n=== NFC module UART capture ===\r\n");
  Dbg_Printf("[CFG] reader=%lu 8N1; PC=115200 8N1\r\n",
             (unsigned long)huart2.Init.BaudRate);
  Console_Help();
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    Console_Task();
    Log_Task();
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
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE2);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 84;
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
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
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
