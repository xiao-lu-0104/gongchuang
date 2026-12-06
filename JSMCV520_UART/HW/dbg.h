/**
  ******************************************************************************
  * @file    dbg.h
  * @brief   Simple debug console on a UART (no printf / no MicroLIB required).
  *
  *  Why not plain printf()?
  *  With Keil's default C library, printf() is retargeted through semihosting,
  *  which hangs when no debugger is attached.  Here we format with vsnprintf()
  *  and send the bytes with HAL_UART_Transmit(), so it works standalone, with
  *  or without MicroLIB.
  *
  *  Usage:
  *      Dbg_Init(&huart2);
  *      Dbg_Printf("[CARD] UID=%02X %02X\r\n", uid[0], uid[1]);
  *      Dbg_Hex(buf, 16);          // "B5 E7 B6 AF ..."
  ******************************************************************************
  */

#ifndef __DBG_H
#define __DBG_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "main.h"

/* Set to 0 for the final build to remove every debug call. */
#ifndef DBG_ENABLE
#define DBG_ENABLE      1
#endif

/* Max length of one formatted line. */
#define DBG_LINE_MAX    160u

#if DBG_ENABLE

/**
  * @brief  Bind the UART used as debug console (115200 8N1).
  */
void Dbg_Init(UART_HandleTypeDef *huart);

/**
  * @brief  printf-like output, supports %s %c %d %u %x %X %02X %lu etc.
  */
void Dbg_Printf(const char *fmt, ...);

/**
  * @brief  Send a plain string.
  */
void Dbg_Write(const char *s);

/**
  * @brief  Send bytes as upper case hex separated by spaces (max 40 bytes).
  */
void Dbg_Hex(const uint8_t *data, uint16_t len);

#else /* DBG_ENABLE == 0 : compile everything out */

#define Dbg_Init(h)         ((void)(h))
#define Dbg_Printf(...)     ((void)0)
#define Dbg_Write(s)        ((void)(s))
#define Dbg_Hex(d, l)       ((void)(d))

#endif

#ifdef __cplusplus
}
#endif

#endif /* __DBG_H */
