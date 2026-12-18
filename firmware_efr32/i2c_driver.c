#include "i2c_driver.h"
#include "sl_i2cspm_instances.h"
#include <string.h>

#define APP_I2C_INSTANCE  sl_i2cspm_inst

static uint32_t g_i2c_errors = 0;

static bool i2c_transfer(uint8_t addr7,
                         uint16_t flags,
                         uint8_t *tx_buf,
                         uint16_t tx_len,
                         uint8_t *rx_buf,
                         uint16_t rx_len)
{
  I2C_TransferSeq_TypeDef seq = { 0 };
  seq.addr        = (uint16_t)(addr7 << 1);
  seq.flags       = flags;
  seq.buf[0].data = tx_buf;
  seq.buf[0].len  = tx_len;
  seq.buf[1].data = rx_buf;
  seq.buf[1].len  = rx_len;

  I2C_TransferReturn_TypeDef ret = I2CSPM_Transfer(APP_I2C_INSTANCE, &seq);
  if (ret != i2cTransferDone) {
    g_i2c_errors++;
    return false;
  }
  return true;
}

bool i2c_write_bytes(uint8_t addr7, const uint8_t *buf, size_t len)
{
  uint8_t tx_copy[32];
  if (buf == NULL || len == 0 || len > sizeof(tx_copy)) {
    return false;
  }
  memcpy(tx_copy, buf, len);
  return i2c_transfer(addr7, I2C_FLAG_WRITE, tx_copy, (uint16_t)len, NULL, 0);
}

bool i2c_read_bytes(uint8_t addr7, uint8_t *buf, size_t len)
{
  if (buf == NULL || len == 0) {
    return false;
  }
  /* EMLIB I2C_FLAG_READ su dung seq.buf[0] cho du lieu nhan */
  return i2c_transfer(addr7, I2C_FLAG_READ, buf, (uint16_t)len, NULL, 0);
}

bool i2c_write_reg8(uint8_t addr7, uint8_t reg, uint8_t val)
{
  uint8_t pkt[2] = { reg, val };
  return i2c_transfer(addr7, I2C_FLAG_WRITE, pkt, 2, NULL, 0);
}

bool i2c_read_reg8(uint8_t addr7, uint8_t reg, uint8_t *val)
{
  if (val == NULL) {
    return false;
  }
  return i2c_transfer(addr7, I2C_FLAG_WRITE_READ, &reg, 1, val, 1);
}

bool i2c_write_reg16_be(uint8_t addr7, uint8_t reg, uint16_t val)
{
  uint8_t pkt[3] = {
    reg,
    (uint8_t)((val >> 8) & 0xFFU),
    (uint8_t)(val & 0xFFU)
  };
  return i2c_transfer(addr7, I2C_FLAG_WRITE, pkt, 3, NULL, 0);
}

bool i2c_read_reg16_be(uint8_t addr7, uint8_t reg, uint16_t *val)
{
  uint8_t buf[2] = { 0, 0 };
  if (val == NULL) {
    return false;
  }
  if (!i2c_transfer(addr7, I2C_FLAG_WRITE_READ, &reg, 1, buf, 2)) {
    return false;
  }
  *val = (uint16_t)(((uint16_t)buf[0] << 8) | buf[1]);
  return true;
}

bool i2c_write_multi(uint8_t addr7, uint8_t start_reg, const uint8_t *buf, size_t len)
{
  uint8_t pkt[32];
  if (buf == NULL || len == 0 || len > (sizeof(pkt) - 1U)) {
    return false;
  }
  pkt[0] = start_reg;
  memcpy(&pkt[1], buf, len);
  return i2c_transfer(addr7, I2C_FLAG_WRITE, pkt, (uint16_t)(len + 1U), NULL, 0);
}

bool i2c_read_multi(uint8_t addr7, uint8_t start_reg, uint8_t *buf, size_t len)
{
  if (buf == NULL || len == 0) {
    return false;
  }
  return i2c_transfer(addr7, I2C_FLAG_WRITE_READ, &start_reg, 1, buf, (uint16_t)len);
}

uint32_t i2c_get_error_count(void)
{
  return g_i2c_errors;
}
