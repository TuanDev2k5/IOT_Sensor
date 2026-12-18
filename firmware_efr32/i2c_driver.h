#ifndef I2C_DRIVER_H
#define I2C_DRIVER_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "em_i2c.h"

/* Tat ca ham nhan dia chi I2C 7-bit (vi du BH1750 = 0x23 / 0x5C) */
bool i2c_write_bytes(uint8_t addr7, const uint8_t *buf, size_t len);
bool i2c_read_bytes(uint8_t addr7, uint8_t *buf, size_t len);
bool i2c_write_reg8(uint8_t addr7, uint8_t reg, uint8_t val);
bool i2c_read_reg8(uint8_t addr7, uint8_t reg, uint8_t *val);
bool i2c_write_reg16_be(uint8_t addr7, uint8_t reg, uint16_t val);
bool i2c_read_reg16_be(uint8_t addr7, uint8_t reg, uint16_t *val);
bool i2c_write_multi(uint8_t addr7, uint8_t start_reg, const uint8_t *buf, size_t len);
bool i2c_read_multi(uint8_t addr7, uint8_t start_reg, uint8_t *buf, size_t len);
uint32_t i2c_get_error_count(void);

#endif /* I2C_DRIVER_H */
