/**
  ******************************************************************************
  * @file    i2c_soft.c
  * @brief   Bit-banged I2C master on PB8 (SCL) / PB9 (SDA), ~50 kHz.
  ******************************************************************************
  */

/* Includes ------------------------------------------------------------------*/
#include "i2c_soft.h"
#include <stddef.h>

/* Private define ------------------------------------------------------------*/
#define I2C_SCL_PORT    GPIOB
#define I2C_SCL_PIN     GPIO_PIN_8
#define I2C_SDA_PORT    GPIOB
#define I2C_SDA_PIN     GPIO_PIN_9

/* Number of loop steps per half bit.  40 steps is roughly 10 us at 84 MHz,
   which gives about 50 kHz - slow enough to survive weak pull-ups and long
   jumper wires.                                                        */
#define I2C_DELAY_LOOPS 300u

/* Private macro -------------------------------------------------------------*/
#define SCL_HIGH()      HAL_GPIO_WritePin(I2C_SCL_PORT, I2C_SCL_PIN, GPIO_PIN_SET)
#define SCL_LOW()       HAL_GPIO_WritePin(I2C_SCL_PORT, I2C_SCL_PIN, GPIO_PIN_RESET)
#define SDA_HIGH()      HAL_GPIO_WritePin(I2C_SDA_PORT, I2C_SDA_PIN, GPIO_PIN_SET)
#define SDA_LOW()       HAL_GPIO_WritePin(I2C_SDA_PORT, I2C_SDA_PIN, GPIO_PIN_RESET)
#define SDA_READ()      HAL_GPIO_ReadPin(I2C_SDA_PORT, I2C_SDA_PIN)

/* Private functions ---------------------------------------------------------*/

static void i2c_delay(void)
{
    volatile uint32_t i;

    for (i = 0u; i < I2C_DELAY_LOOPS; i++)
    {
        __NOP();
    }
}

static void i2c_start(void)
{
    SDA_HIGH();
    SCL_HIGH();
    i2c_delay();
    SDA_LOW();                  /* SDA falls while SCL is high: START */
    i2c_delay();
    SCL_LOW();
    i2c_delay();
}

static void i2c_stop(void)
{
    SDA_LOW();
    i2c_delay();
    SCL_HIGH();
    i2c_delay();
    SDA_HIGH();                 /* SDA rises while SCL is high: STOP */
    i2c_delay();
}

/**
  * @brief  Shift out one byte, MSB first.
  * @retval 0 = ACK received, 1 = NACK
  */
static uint8_t i2c_write_byte(uint8_t b)
{
    uint8_t i;
    uint8_t nack;

    for (i = 0u; i < 8u; i++)
    {
        if ((b & 0x80u) != 0u)
        {
            SDA_HIGH();
        }
        else
        {
            SDA_LOW();
        }
        b = (uint8_t)(b << 1);
        i2c_delay();
        SCL_HIGH();
        i2c_delay();
        SCL_LOW();
        i2c_delay();
    }

    SDA_HIGH();                 /* release SDA so the slave can ACK */
    i2c_delay();
    SCL_HIGH();
    i2c_delay();
    nack = (SDA_READ() == GPIO_PIN_SET) ? 1u : 0u;
    SCL_LOW();
    i2c_delay();

    return nack;
}

/**
  * @brief  Shift in one byte, MSB first.
  * @param  ack  1 = send ACK after the byte, 0 = send NACK
  */
static uint8_t i2c_read_byte(uint8_t ack)
{
    uint8_t i;
    uint8_t b = 0u;

    SDA_HIGH();                 /* release SDA */
    for (i = 0u; i < 8u; i++)
    {
        i2c_delay();
        SCL_HIGH();
        i2c_delay();
        b = (uint8_t)(b << 1);
        if (SDA_READ() == GPIO_PIN_SET)
        {
            b = (uint8_t)(b | 0x01u);
        }
        SCL_LOW();
    }

    if (ack != 0u)
    {
        SDA_LOW();              /* ACK */
    }
    else
    {
        SDA_HIGH();             /* NACK */
    }
    i2c_delay();
    SCL_HIGH();
    i2c_delay();
    SCL_LOW();
    i2c_delay();
    SDA_HIGH();

    return b;
}

/* Exported functions --------------------------------------------------------*/

void I2C_SoftInit(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();

    gpio.Pin   = I2C_SCL_PIN | I2C_SDA_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_OD;
    gpio.Pull  = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &gpio);

    SDA_HIGH();
    SCL_HIGH();
}

uint8_t I2C_Probe(uint8_t addr7)
{
    uint8_t nack;

    i2c_start();
    nack = i2c_write_byte((uint8_t)(addr7 << 1));
    i2c_stop();

    return (nack == 0u) ? 1u : 0u;
}

uint8_t I2C_Write(uint8_t addr7, const uint8_t *data, uint16_t len)
{
    uint16_t i;

    if (data == NULL)
    {
        return 0xFFu;
    }

    i2c_start();
    if (i2c_write_byte((uint8_t)(addr7 << 1)) != 0u)
    {
        i2c_stop();
        return 0xFFu;                   /* address itself was not acknowledged */
    }
    for (i = 0u; i < len; i++)
    {
        if (i2c_write_byte(data[i]) != 0u)
        {
            i2c_stop();
            return (uint8_t)(i + 1u);   /* 1-based index of the rejected byte   */
        }
    }
    i2c_stop();

    return 0u;
}

uint8_t I2C_Read(uint8_t addr7, uint8_t *data, uint16_t len)
{
    uint16_t i;

    if ((data == NULL) || (len == 0u))
    {
        return 1u;
    }

    i2c_start();
    if (i2c_write_byte((uint8_t)((addr7 << 1) | 0x01u)) != 0u)
    {
        i2c_stop();
        return 1u;
    }
    for (i = 0u; i < len; i++)
    {
        data[i] = i2c_read_byte((i + 1u < len) ? 1u : 0u);
    }
    i2c_stop();

    return 0u;
}
