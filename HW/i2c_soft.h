/**
  ******************************************************************************
  * @file    i2c_soft.h
  * @brief   Software (bit-banged) I2C master on PB8 = SCL, PB9 = SDA.
  *
  *  Used because the PN532 carrier does not reliably answer over UART.
  *  I2C gives a per-byte ACK, so "module present / absent" is measurable.
  *
  *  Wiring:  PN532 SCL -> PB8, PN532 SDA -> PB9, GND common.
  *  The PN532 board normally has 10 k pull-ups on SDA/SCL; the internal
  *  pull-ups of the STM32 (~40 k) are enabled as a fallback.
  ******************************************************************************
  */

#ifndef __I2C_SOFT_H
#define __I2C_SOFT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include "main.h"

/**
  * @brief  Configure PB8 / PB9 as open-drain outputs with pull-ups.
  */
void I2C_SoftInit(void);

/**
  * @brief  Send START + address, return 1 when the device answered with ACK.
  */
uint8_t I2C_Probe(uint8_t addr7);

/**
  * @brief  Write len bytes to addr7.  returns 0 = OK, 1 = NACK / error.
  */
uint8_t I2C_Write(uint8_t addr7, const uint8_t *data, uint16_t len);

/**
  * @brief  Read len bytes from addr7.  returns 0 = OK, 1 = NACK / error.
  */
uint8_t I2C_Read(uint8_t addr7, uint8_t *data, uint16_t len);

#ifdef __cplusplus
}
#endif

#endif /* __I2C_SOFT_H */
