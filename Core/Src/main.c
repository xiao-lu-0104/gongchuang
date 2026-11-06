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
#include "pn532.h"
#include "dbg.h"
#include <string.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* --- where to look for the GB2312 string on the tag ----------------------- */
/* MIFARE Classic: blocks 1..15 are scanned, block 4/7/11/15... (block % 4 == 3)
   is the sector trailer and is skipped automatically.                       */
#define CARD_MFC_FIRST_BLOCK    1u
#define CARD_MFC_LAST_BLOCK     15u

/* MIFARE Ultralight / NTAG: pages 4..27 (each read returns 4 pages) */
#define CARD_UL_FIRST_PAGE      4u
#define CARD_UL_READ_COUNT      6u

/* factory key A, used for the blocks above */
#define CARD_KEY_A_DEFAULT      {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu}

/* --- timing / buffers ----------------------------------------------------- */
#define CARD_TEXT_MAX           40u
#define CARD_POLL_TIMEOUT_MS    300u   /* keep > PN532 internal scan time */
#define CARD_MISS_LIMIT         3u
#define PN532_RETRY_MS          500u

/* 1 = dump every readable block to the debug UART, 0 = stay silent */
#define CARD_DUMP_BLOCKS        1

/* 1 = print every byte received from the PN532 (debug only) */
#define PN532_TRACE_RX          1

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
/* Result of the last card read - the voice module can use it directly. */
char     g_cardText[CARD_TEXT_MAX];   /* GB2312 / ASCII string, NUL terminated */
uint8_t  g_cardTextLen;               /* number of bytes in g_cardText          */
uint8_t  g_cardUid[10];               /* card serial number (UID)               */
uint8_t  g_cardUidLen;

static uint8_t  g_pn532Ready;         /* 1 = module answered and configured     */
static uint8_t  g_cardOn;             /* 1 = card currently in the field        */
static uint8_t  g_missCount;          /* consecutive "no card" answers          */
static uint8_t  g_lastUid[10];        /* UID of the card being reported         */
static uint8_t  g_lastUidLen;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

#if PN532_TRACE_RX
/**
  * @brief  Print every byte coming back from the PN532 (raw hex).
  */
static void Pn532_RxTrace(uint8_t c)
{
  Dbg_Printf("%02X ", c);
}
#endif

/**
  * @brief  Format a UID as upper case hex text (fallback "card number").
  */
static void Card_UidToText(const uint8_t *uid, uint8_t uidLen, char *out, uint8_t outMax)
{
  static const char hex[] = "0123456789ABCDEF";
  uint8_t i;
  uint8_t n = 0u;

  if ((out == NULL) || (outMax < 3u))
  {
    if ((out != NULL) && (outMax > 0u))
    {
      out[0] = '\0';
    }
    return;
  }
  if (uidLen > (uint8_t)((outMax - 1u) / 2u))
  {
    uidLen = (uint8_t)((outMax - 1u) / 2u);
  }
  for (i = 0u; i < uidLen; i++)
  {
    out[n++] = hex[uid[i] >> 4];
    out[n++] = hex[uid[i] & 0x0Fu];
  }
  out[n] = '\0';
}

/**
  * @brief  Read a MIFARE Classic card and return the best readable block.
  * @retval text length, 0 = nothing readable found
  */
static uint8_t Card_ReadClassic(uint8_t target, const uint8_t *uid, uint8_t uidLen,
                                char *text, uint8_t textMax)
{
  static const uint8_t key[6] = CARD_KEY_A_DEFAULT;
  uint8_t block;
  uint8_t buf[16];
  char    tmp[CARD_TEXT_MAX];
  uint8_t best = 0u;

  for (block = CARD_MFC_FIRST_BLOCK; block <= CARD_MFC_LAST_BLOCK; block++)
  {
    uint8_t len;

    if ((block % 4u) == 3u)
    {
      continue;                       /* sector trailer: keys + access bits */
    }
    /* a sector can only be read after a successful authentication */
    if (PN532_MifareAuth(target, block, 0u, key, uid, uidLen) != PN532_OK)
    {
      continue;
    }
    if (PN532_MifareRead(target, block, buf) != PN532_OK)
    {
      continue;
    }

    len = PN532_ExtractText(buf, 16u, tmp, (uint8_t)sizeof(tmp));
#if CARD_DUMP_BLOCKS
    Dbg_Printf("[MFC ] blk%02u: ", block);
    Dbg_Hex(buf, 16u);
    Dbg_Printf("  len=%u\r\n", len);
#endif
    if (len > best)
    {
      best = len;
      if (best > (uint8_t)(textMax - 1u))
      {
        best = (uint8_t)(textMax - 1u);
      }
      memcpy(text, tmp, (size_t)best);
      text[best] = '\0';
    }
  }
  return best;
}

/**
  * @brief  Read a MIFARE Ultralight / NTAG card (no authentication needed).
  * @retval text length, 0 = nothing readable found
  */
static uint8_t Card_ReadUltralight(uint8_t target, char *text, uint8_t textMax)
{
  uint8_t buf[16];
  char    tmp[CARD_TEXT_MAX];
  uint8_t best = 0u;
  uint8_t i;

  for (i = 0u; i < CARD_UL_READ_COUNT; i++)
  {
    uint8_t page = (uint8_t)(CARD_UL_FIRST_PAGE + (4u * i));
    uint8_t len;

    if (PN532_MifareRead(target, page, buf) != PN532_OK)
    {
      break;
    }
    len = PN532_ExtractText(buf, 16u, tmp, (uint8_t)sizeof(tmp));
#if CARD_DUMP_BLOCKS
    Dbg_Printf("[UL  ] pg%02u: ", page);
    Dbg_Hex(buf, 16u);
    Dbg_Printf("  len=%u\r\n", len);
#endif
    if (len > best)
    {
      best = len;
      if (best > (uint8_t)(textMax - 1u))
      {
        best = (uint8_t)(textMax - 1u);
      }
      memcpy(text, tmp, (size_t)best);
      text[best] = '\0';
    }
  }
  return best;
}

/**
  * @brief  Hook called once for every newly detected card.
  *         Connect the voice module here.
  */
static void App_OnCard(const PN532_Target *t, const char *text, uint8_t textLen)
{
  (void)t;
  (void)text;
  (void)textLen;

  /* TODO: voice playback, e.g. Voice_PlayText(text, textLen);             */
}

/**
  * @brief  Read UID + data of the detected card and report it.
  */
static void Card_Handle(const PN532_Target *t)
{
  uint8_t len = 0u;

  memcpy(g_cardUid, t->uid, t->uidLen);
  g_cardUidLen = t->uidLen;
  g_cardText[0] = '\0';

  Dbg_Printf("\r\n[CARD] UID=");
  Dbg_Hex(t->uid, t->uidLen);
  Dbg_Printf(" (%u byte) ATQA=%02X%02X SAK=%02X\r\n",
             t->uidLen, t->sensRes[0], t->sensRes[1], t->selRes);

  if (t->uidLen == 4u)                  /* MIFARE Classic 1K / 4K        */
  {
    len = Card_ReadClassic(t->target, t->uid, t->uidLen, g_cardText, CARD_TEXT_MAX);
  }
  else if (t->uidLen == 7u)             /* MIFARE Ultralight / NTAG      */
  {
    len = Card_ReadUltralight(t->target, g_cardText, CARD_TEXT_MAX);
  }

  if (len == 0u)                        /* nothing readable: use the UID */
  {
    Dbg_Write("[TEXT] no readable text on card, fallback to UID\r\n");
    Card_UidToText(t->uid, t->uidLen, g_cardText, CARD_TEXT_MAX);
    len = (uint8_t)strlen(g_cardText);
  }
  g_cardTextLen = len;

  Dbg_Printf("[TEXT] len=%u hex=", g_cardTextLen);
  Dbg_Hex((const uint8_t *)g_cardText, g_cardTextLen);
  Dbg_Printf("\r\n[TEXT] str=%s\r\n", g_cardText);

  App_OnCard(t, g_cardText, g_cardTextLen);
}

/**
  * @brief  Polling task: must be called continuously from the main loop.
  */
static void Card_Task(void)
{
  static uint32_t lastTryTick = 0u;
  static uint16_t retryCount = 0u;
  PN532_Target t;
  uint8_t r;

  if (g_pn532Ready == 0u)               /* module not ready yet: retry     */
  {
    uint32_t ver = 0u;

    if ((uint32_t)(HAL_GetTick() - lastTryTick) < PN532_RETRY_MS)
    {
      return;
    }
    lastTryTick = HAL_GetTick();

    if ((PN532_GetFirmwareVersion(&ver) == PN532_OK) &&
        (PN532_SAMConfiguration() == PN532_OK))
    {
      g_pn532Ready = 1u;                /* PN532 alive and in reader mode  */
      retryCount   = 0u;
      Dbg_Printf("[PN532] firmware=0x%08X, SAMConfiguration OK\r\n", (unsigned)ver);
    }
    else
    {
      retryCount++;
      if ((retryCount == 1u) || ((retryCount % 5u) == 0u))
      {
        Dbg_Printf("\r\n[PN532] no answer on USART1, attempt %u\r\n", retryCount);
      }
    }
    return;
  }

  r = PN532_ListPassiveTarget(&t, CARD_POLL_TIMEOUT_MS);

  if (r == PN532_OK)
  {
    g_missCount = 0u;

    /* report a card only once, until it leaves the field */
    if ((g_cardOn == 0u) || (g_lastUidLen != t.uidLen) ||
        (memcmp(g_lastUid, t.uid, t.uidLen) != 0))
    {
      g_cardOn     = 1u;
      g_lastUidLen = t.uidLen;
      memcpy(g_lastUid, t.uid, t.uidLen);

      Card_Handle(&t);
    }
  }
  else if (r == PN532_NO_CARD)
  {
    if ((g_cardOn != 0u) && (++g_missCount >= CARD_MISS_LIMIT))
    {
      g_cardOn     = 0u;
      g_lastUidLen = 0u;
      Dbg_Write("[CARD] removed\r\n");
    }
  }
  else                                  /* communication lost: re-init     */
  {
    g_pn532Ready = 0u;
    g_cardOn     = 0u;
    g_lastUidLen = 0u;
    Dbg_Write("[PN532] communication lost, re-initialising\r\n");
    (void)PN532_Init(&huart1);          /* drop stale bytes in the UART    */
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
  Dbg_Init(&huart2);          /* debug console on USART2 (PA2/PA3, 115200) */
  Dbg_Printf("\r\n=== gongchuang card reader ===\r\n");
  Dbg_Printf("[BOOT] built %s %s\r\n", __DATE__, __TIME__);

#if PN532_TRACE_RX
  PN532_TraceRx = Pn532_RxTrace;
  Dbg_Write("[DBG] PN532 RX trace on - any byte from USART1 is shown below\r\n");
#endif

  PN532_Init(&huart1);        /* PN532 HSU is connected to USART1 (115200) */
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    Card_Task();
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
