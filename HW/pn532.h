/**
  ******************************************************************************
  * @file    pn532.h
  * @brief   PN532 NFC reader driver over HSU (UART) for STM32 HAL.
  *
  *  Wiring (PN532 module must be switched to HSU / UART mode):
  *      PN532 TXD  --->  MCU RX   (PA10 / USART1_RX)
  *      PN532 RXD  <---  MCU TX   (PA9  / USART1_TX)
  *      PN532 VCC  --->  5V  (the red board has its own 3.3V LDO, feeding it
  *                           3.3V can drop below the PN532 minimum)
  *      PN532 GND  --->  GND
  *  PA9/PA10 are 5V tolerant (FT) pins, so a 5V TXD is acceptable.
  *
  *  Red board DIP switch: HSU  = SW1 OFF / SW2 ON   (check the silkscreen)
  *                        I2C  = SW1 ON  / SW2 OFF
  *                        SPI  = SW1 OFF / SW2 OFF
  *
  *  Default HSU speed is 115200, 8 data bits, no parity, 1 stop bit, which is
  *  exactly what MX_USART1_UART_Init() generates.
  ******************************************************************************
  */

#ifndef __PN532_H
#define __PN532_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "main.h"

/* Transport selection -------------------------------------------------------*/
/* 1 = software I2C (SCL = PB8, SDA = PB9), 0 = HSU / UART.                  */
#define PN532_USE_I2C       1
#define PN532_I2C_ADDR      0x24u

/* 1 = dump every I2C transaction to the debug UART */
#define PN532_I2C_DEBUG     0

/* Return codes --------------------------------------------------------------*/
#define PN532_OK            0u   /* success                                   */
#define PN532_ERR_TIMEOUT   1u   /* no answer from the module                 */
#define PN532_ERR_FRAME     2u   /* bad length / checksum                     */
#define PN532_ERR_ACK       3u   /* ACK frame not received                    */
#define PN532_ERR_RESP      4u   /* unexpected response code                  */
#define PN532_ERR_STATUS    5u   /* PN532 / card returned a non-zero status   */
#define PN532_ERR_PARAM     6u   /* bad argument                              */
#define PN532_NO_CARD       7u   /* command OK, but no card in the field      */

/* PN532 command codes -------------------------------------------------------*/
#define PN532_CMD_GET_FW_VERSION     0x02u
#define PN532_CMD_SAM_CONFIGURATION  0x14u
#define PN532_CMD_IN_LIST_PASSIVE    0x4Au
#define PN532_CMD_IN_DATA_EXCHANGE   0x40u

/* MIFARE commands, sent through InDataExchange -----------------------------*/
#define MIFARE_AUTH_A   0x60u
#define MIFARE_AUTH_B   0x61u
#define MIFARE_READ     0x30u
#define MIFARE_WRITE    0xA0u

/* Detected passive target ---------------------------------------------------*/
typedef struct
{
    uint8_t uid[10];      /* card serial number (UID), 4 / 7 / 10 bytes       */
    uint8_t uidLen;       /* number of valid bytes in uid[]                   */
    uint8_t sensRes[2];   /* ATQA                                             */
    uint8_t selRes;       /* SAK, 0x08 = MIFARE Classic 1K                    */
    uint8_t target;       /* logical target number used by InDataExchange     */
} PN532_Target;

/* API -----------------------------------------------------------------------*/

/**
  * @brief  Bind the UART used by the PN532 and flush stale bytes.
  * @param  huart UART handle, must already be initialised (115200 8N1).
  */
uint8_t PN532_Init(UART_HandleTypeDef *huart);

/**
  * @brief  Read the firmware version of the module.
  * @param  version  out: (IC << 24) | (Ver << 16) | (Rev << 8) | Support
  */
uint8_t PN532_GetFirmwareVersion(uint32_t *version);

/**
  * @brief  Configure the PN532 for normal (reader) mode. Call once after reset.
  */
uint8_t PN532_SAMConfiguration(void);

/**
  * @brief  Look for one ISO14443A card in the RF field.
  * @param  t          out: card description
  * @param  timeout_ms how long to wait for the answer
  * @retval PN532_OK, PN532_NO_CARD or an error code
  */
uint8_t PN532_ListPassiveTarget(PN532_Target *t, uint32_t timeout_ms);

/**
  * @brief  MIFARE Classic authentication (Key A or Key B).
  * @param  keyType  0 = Key A, 1 = Key B
  * @param  key      6-byte key
  * @param  uid      card UID (4 bytes for MIFARE Classic)
  */
uint8_t PN532_MifareAuth(uint8_t target, uint8_t block, uint8_t keyType,
                         const uint8_t key[6], const uint8_t *uid, uint8_t uidLen);

/**
  * @brief  Read one 16-byte block (MIFARE Classic) or 4 pages (Ultralight/NTAG).
  * @param  block block number (Classic) / first page number (Ultralight)
  * @param  out   16 bytes read from the card
  * @note   For MIFARE Classic a successful PN532_MifareAuth() of the same
  *         sector must be issued first.
  */
uint8_t PN532_MifareRead(uint8_t target, uint8_t block, uint8_t out[16]);

/**
  * @brief  Generic InDataExchange helper (raw MIFARE command passthrough).
  */
uint8_t PN532_InDataExchange(uint8_t target, const uint8_t *tx, uint8_t txLen,
                             uint8_t *rx, uint8_t *rxLen, uint32_t timeout_ms);

/**
  * @brief  Extract the longest readable string (ASCII + GB2312) from raw card
  *         data. Padding (0x00 / 0xFF) and protocol headers are skipped.
  * @retval number of bytes written to out (out is NUL terminated)
  */
uint8_t PN532_ExtractText(const uint8_t *src, uint8_t srcLen,
                          char *out, uint8_t outMax);

/**
  * @brief  Optional debug hook, called once for every byte received from the
  *         module. Leave NULL in normal use.
  */
extern void (*PN532_TraceRx)(uint8_t byte);

#ifdef __cplusplus
}
#endif

#endif /* __PN532_H */
