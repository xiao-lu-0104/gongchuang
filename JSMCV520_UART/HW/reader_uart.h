#ifndef READER_UART_H
#define READER_UART_H

#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    uint32_t tick;
    uint8_t value;
} ReaderUartByte;

typedef struct
{
    uint32_t bytes;
    uint32_t errors;
    uint32_t dropped;
} ReaderUartStats;

/* Start a new capture at the given baud rate after USART2 initialization. */
void ReaderUart_SetBaud(uint32_t baud);
bool ReaderUart_Read(ReaderUartByte *byte);
ReaderUartStats ReaderUart_GetStats(void);

#endif
