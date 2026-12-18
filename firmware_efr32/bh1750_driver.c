#include "bh1750_driver.h"
#include "i2c_driver.h"
#include "sl_sleeptimer.h"
#include <string.h>

/* Opcodes BH1750FVI */
#define BH1750_CMD_POWER_DOWN     0x00U
#define BH1750_CMD_POWER_ON       0x01U
#define BH1750_CMD_RESET          0x07U
#define BH1750_CMD_CONT_HRES_MODE 0x10U  /* 1 lx resolution, ~120 ms */

#define BH1750_FILTER_WIN         5U

static bool     g_bh_ready     = false;
static uint8_t  g_active_addr  = BH1750_I2C_ADDR_LOW;
static uint32_t g_err_count    = 0;

static uint16_t g_win[BH1750_FILTER_WIN];
static uint8_t  g_win_cnt      = 0;
static uint8_t  g_win_idx      = 0;
static bool     g_ema_init     = false;
static int32_t  g_ema_val_x10  = 0;

static bool bh1750_send_cmd(uint8_t addr7, uint8_t cmd)
{
  return i2c_write_bytes(addr7, &cmd, 1U);
}

static bool bh1750_try_init_addr(uint8_t addr7)
{
  if (!bh1750_send_cmd(addr7, BH1750_CMD_POWER_ON)) {
    return false;
  }
  if (!bh1750_send_cmd(addr7, BH1750_CMD_RESET)) {
    return false;
  }
  if (!bh1750_send_cmd(addr7, BH1750_CMD_CONT_HRES_MODE)) {
    return false;
  }
  return true;
}

static uint16_t apply_lux_filter(uint16_t raw_lux, filter_mode_t mode)
{
  g_win[g_win_idx] = raw_lux;
  g_win_idx = (uint8_t)((g_win_idx + 1U) % BH1750_FILTER_WIN);
  if (g_win_cnt < BH1750_FILTER_WIN) {
    g_win_cnt++;
  }

  if (mode == FILTER_NONE) {
    return raw_lux;
  }

  if (mode == FILTER_MOVING_AVG) {
    uint32_t sum = 0;
    for (uint8_t i = 0; i < g_win_cnt; i++) {
      sum += g_win[i];
    }
    return (uint16_t)(sum / g_win_cnt);
  }

  if (mode == FILTER_MEDIAN5) {
    uint16_t sorted[BH1750_FILTER_WIN];
    memcpy(sorted, g_win, sizeof(sorted));
    for (uint8_t i = 0; i < g_win_cnt; i++) {
      for (uint8_t j = (uint8_t)(i + 1U); j < g_win_cnt; j++) {
        if (sorted[j] < sorted[i]) {
          uint16_t tmp = sorted[i];
          sorted[i] = sorted[j];
          sorted[j] = tmp;
        }
      }
    }
    return sorted[g_win_cnt / 2U];
  }

  /* FILTER_EMA: alpha = 0.30 */
  if (!g_ema_init) {
    g_ema_val_x10 = (int32_t)raw_lux * 10;
    g_ema_init = true;
  } else {
    g_ema_val_x10 = (3 * ((int32_t)raw_lux * 10) + 7 * g_ema_val_x10) / 10;
  }
  return (uint16_t)(g_ema_val_x10 / 10);
}

void bh1750_reset_filter(void)
{
  memset(g_win, 0, sizeof(g_win));
  g_win_cnt     = 0;
  g_win_idx     = 0;
  g_ema_init    = false;
  g_ema_val_x10 = 0;
}

bool bh1750_init(void)
{
  g_bh_ready = false;
  bh1750_reset_filter();

  if (bh1750_try_init_addr(BH1750_I2C_ADDR_LOW)) {
    g_active_addr = BH1750_I2C_ADDR_LOW;
    g_bh_ready = true;
    return true;
  }

  if (bh1750_try_init_addr(BH1750_I2C_ADDR_HIGH)) {
    g_active_addr = BH1750_I2C_ADDR_HIGH;
    g_bh_ready = true;
    return true;
  }

  g_err_count++;
  return false;
}

bh1750_status_t bh1750_read(filter_mode_t filter_mode, bh1750_reading_t *out)
{
  uint8_t raw[2] = { 0, 0 };

  if (out == NULL) {
    return BH1750_I2C_ERR;
  }

  if (!g_bh_ready) {
    if (!bh1750_init()) {
      out->raw_lux      = 0U;
      out->filtered_lux = 0U;
      out->raw_counts   = 0U;
      out->status       = BH1750_I2C_ERR;
      out->active_addr  = g_active_addr;
      out->error_count  = g_err_count;
      return BH1750_I2C_ERR;
    }
    /* Cho phep phep do Continuous H-Res dau tien hoan tat (~120-180 ms) */
    sl_sleeptimer_delay_millisecond(150);
  }

  if (!i2c_read_bytes(g_active_addr, raw, sizeof(raw))) {
    g_err_count++;
    g_bh_ready        = false;
    out->raw_lux      = 0U;
    out->filtered_lux = 0U;
    out->raw_counts   = 0U;
    out->status       = BH1750_I2C_ERR;
    out->active_addr  = g_active_addr;
    out->error_count  = g_err_count;
    return BH1750_I2C_ERR;
  }

  uint16_t counts = (uint16_t)(((uint16_t)raw[0] << 8) | raw[1]);
  /* Cong thuc datasheet BH1750: Lux = counts / 1.2 */
  uint32_t lux32 = ((uint32_t)counts * 10UL + 6UL) / 12UL;
  if (lux32 > 65535UL) {
    lux32 = 65535UL;
  }
  uint16_t raw_lux = (uint16_t)lux32;

  out->raw_counts  = counts;
  out->raw_lux     = raw_lux;
  out->active_addr = g_active_addr;
  out->error_count = g_err_count;

  if (counts == 0xFFFFU) {
    out->status       = BH1750_SATURATED;
    out->filtered_lux = raw_lux;
    return BH1750_SATURATED;
  }

  out->filtered_lux = apply_lux_filter(raw_lux, filter_mode);
  out->status       = BH1750_OK;
  return BH1750_OK;
}
