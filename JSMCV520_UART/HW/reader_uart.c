#include "reader_uart.h"
#include "usart.h"

/* Each entry keeps its receive time so the console can identify idle gaps
   even if USART1 was busy printing when the next data arrived. */
#define RX_QUEUE_SIZE 1024u
#define RX_QUEUE_MASK (RX_QUEUE_SIZE - 1u)
#define RX_ERRORS (USART_SR_PE | USART_SR_FE | USART_SR_NE | USART_SR_ORE)

static volatile ReaderUartByte queue[RX_QUEUE_SIZE];
static volatile uint16_t readIndex;
static volatile uint16_t writeIndex;
static volatile ReaderUartStats stats;

void ReaderUart_SetBaud(uint32_t baud)
{
    HAL_NVIC_DisableIRQ(USART2_IRQn);
    __HAL_UART_DISABLE_IT(&huart2, UART_IT_RXNE);
    __HAL_UART_DISABLE_IT(&huart2, UART_IT_ERR);

    if (huart2.Init.BaudRate != baud)
    {
        huart2.Init.BaudRate = baud;
        if (HAL_UART_Init(&huart2) != HAL_OK)
        {
            Error_Handler();
        }
    }

    /* Reading SR then DR clears stale data and receive error flags. */
    __HAL_UART_CLEAR_OREFLAG(&huart2);
    readIndex = 0u;
    writeIndex = 0u;
    stats.bytes = 0u;
    stats.errors = 0u;
    stats.dropped = 0u;
    HAL_NVIC_ClearPendingIRQ(USART2_IRQn);
    HAL_NVIC_SetPriority(USART2_IRQn, 2u, 0u);
    __HAL_UART_ENABLE_IT(&huart2, UART_IT_ERR);
    __HAL_UART_ENABLE_IT(&huart2, UART_IT_RXNE);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
}

bool ReaderUart_Read(ReaderUartByte *byte)
{
    uint16_t index = readIndex;

    if (index == writeIndex)
    {
        return false;
    }
    byte->tick = queue[index].tick;
    byte->value = queue[index].value;
    readIndex = (uint16_t)((index + 1u) & RX_QUEUE_MASK);
    return true;
}

ReaderUartStats ReaderUart_GetStats(void)
{
    ReaderUartStats snapshot;

    HAL_NVIC_DisableIRQ(USART2_IRQn);
    snapshot = stats;
    HAL_NVIC_EnableIRQ(USART2_IRQn);
    return snapshot;
}

void USART2_IRQHandler(void)
{
    uint32_t status = huart2.Instance->SR;
    uint8_t value;
    uint16_t index;
    uint16_t nextIndex;

    if ((status & (USART_SR_RXNE | RX_ERRORS)) == 0u)
    {
        return;
    }
    value = (uint8_t)huart2.Instance->DR;
    if ((status & RX_ERRORS) != 0u)
    {
        stats.errors++;
        return;
    }
    stats.bytes++;
    index = writeIndex;
    nextIndex = (uint16_t)((index + 1u) & RX_QUEUE_MASK);
    if (nextIndex == readIndex)
    {
        stats.dropped++;
        return;
    }
    queue[index].tick = HAL_GetTick();
    queue[index].value = value;
    writeIndex = nextIndex;
}
