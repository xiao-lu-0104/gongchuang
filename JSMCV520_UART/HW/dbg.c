/**
  ******************************************************************************
  * @file    dbg.c
  * @brief   Simple debug console on a UART.
  ******************************************************************************
  */

/* Includes ------------------------------------------------------------------*/
#include "dbg.h"

#if DBG_ENABLE

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* Private variables ---------------------------------------------------------*/
static UART_HandleTypeDef *s_dbgUart = NULL;

/* Private functions ---------------------------------------------------------*/

/**
  * @brief  Blocking transmit helper.
  */
static void dbg_send(const char *s, uint16_t len)
{
    if ((s_dbgUart == NULL) || (len == 0u))
    {
        return;
    }
    (void)HAL_UART_Transmit(s_dbgUart, (uint8_t *)s, len, 200u);
}

/* Exported functions --------------------------------------------------------*/

void Dbg_Init(UART_HandleTypeDef *huart)
{
    s_dbgUart = huart;
}

void Dbg_Write(const char *s)
{
    if (s == NULL)
    {
        return;
    }
    dbg_send(s, (uint16_t)strlen(s));
}

void Dbg_Printf(const char *fmt, ...)
{
    char    buf[DBG_LINE_MAX];
    va_list ap;
    int     n;

    if ((fmt == NULL) || (s_dbgUart == NULL))
    {
        return;
    }

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    if (n <= 0)
    {
        return;
    }
    if (n > (int)sizeof(buf) - 1)
    {
        n = (int)sizeof(buf) - 1;       /* truncated */
    }
    dbg_send(buf, (uint16_t)n);
}

void Dbg_Hex(const uint8_t *data, uint16_t len)
{
    static const char hex[] = "0123456789ABCDEF";
    char     buf[3u * 40u];
    uint16_t n = 0u;
    uint16_t i;

    if ((data == NULL) || (s_dbgUart == NULL))
    {
        return;
    }
    if (len > 40u)
    {
        len = 40u;
    }

    for (i = 0u; i < len; i++)
    {
        buf[n++] = hex[data[i] >> 4];
        buf[n++] = hex[data[i] & 0x0Fu];
        buf[n++] = ' ';
    }
    if (n > 0u)
    {
        n--;                            /* drop the trailing space */
    }
    dbg_send(buf, n);
}

#endif /* DBG_ENABLE */
