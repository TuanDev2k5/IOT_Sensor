#include "lcd_display.h"
#include <stdio.h>
#include <string.h>
#include "sl_board_control.h"
#include "glib.h"
#include "dmd.h"

static GLIB_Context_t g_glib;
static bool g_lcd_ready = false;

static const char *filter_short_name(filter_mode_t mode)
{
  switch (mode) {
    case FILTER_MOVING_AVG: return "AVG";
    case FILTER_MEDIAN5:    return "MED";
    case FILTER_EMA:        return "EMA";
    case FILTER_NONE:
    default:                return "RAW";
  }
}

bool lcd_display_init(void)
{
  sl_status_t sc = sl_board_enable_display();
  if (sc != SL_STATUS_OK) {
    g_lcd_ready = false;
    return false;
  }

  if (DMD_init(0) != DMD_OK) {
    g_lcd_ready = false;
    return false;
  }

  if (GLIB_contextInit(&g_glib) != GLIB_OK) {
    g_lcd_ready = false;
    return false;
  }

  g_glib.backgroundColor = White;
  g_glib.foregroundColor = Black;
  g_lcd_ready = true;
  return true;
}

void lcd_display_render(const bh1750_reading_t *s1,
                        const sensor2_data_t *s2,
                        const lcd_status_t *st)
{
  char line[28];

  if (!g_lcd_ready || s1 == NULL || s2 == NULL || st == NULL) {
    return;
  }

  GLIB_clear(&g_glib);

  /* Khung vien man hinh 128x128 */
  GLIB_Rectangle_t border = { 1, 1, 126, 126 };
  GLIB_drawRect(&g_glib, &border);

  /* Tieu de */
  GLIB_setFont(&g_glib, (GLIB_Font_t *)&GLIB_FontNormal8x8);
#if IOT_NODE_ID == 0
  GLIB_drawStringOnLine(&g_glib, "IOT DO AN 2026", 0, GLIB_ALIGN_CENTER, 0, 5, true);
#else
  GLIB_drawStringOnLine(&g_glib, DEVICE_BLE_NAME, 0, GLIB_ALIGN_CENTER, 0, 5, true);
#endif
  GLIB_drawLineH(&g_glib, 4, 17, 123);

  /* Font 6x8 cho du lieu chi tiet (21 ky tu/dong) */
  GLIB_setFont(&g_glib, (GLIB_Font_t *)&GLIB_FontNarrow6x8);

  /* Cam bien 1: GY-302 BH1750 (I2C) */
#if IOT_NODE_ID == 3
  snprintf(line, sizeof(line), "Soil AO:%4u /4095", s2->soil.raw);
  GLIB_drawStringOnLine(&g_glib, line, 2, GLIB_ALIGN_LEFT, 5, 4, true);
  snprintf(line, sizeof(line), "~%4u mV  DO:%u", s2->soil.millivolts, s2->soil.digital_level);
  GLIB_drawStringOnLine(&g_glib, line, 3, GLIB_ALIGN_LEFT, 5, 4, true);
#else
  if ((st->sensor_mask & SENSOR_MASK_S1) == 0U) {
    snprintf(line, sizeof(line), "S1(I2C): OFF");
  } else if (s1->status == BH1750_OK) {
    snprintf(line, sizeof(line), "S1(I2C): %5u lx", (unsigned int)s1->filtered_lux);
  } else if (s1->status == BH1750_SATURATED) {
    snprintf(line, sizeof(line), "S1(I2C): SATURATED");
  } else {
    snprintf(line, sizeof(line), "S1(I2C): I2C ERR");
  }
  GLIB_drawStringOnLine(&g_glib, line, 2, GLIB_ALIGN_LEFT, 5, 4, true);

  if ((st->sensor_mask & SENSOR_MASK_S1) != 0U &&
      (s1->status == BH1750_OK || s1->status == BH1750_SATURATED)) {
    snprintf(line, sizeof(line), " Raw:%5u  Err:%lu",
             (unsigned int)s1->raw_lux, (unsigned long)s1->error_count);
  } else {
    snprintf(line, sizeof(line), " Addr:0x%02X Err:%lu",
             (unsigned int)s1->active_addr, (unsigned long)s1->error_count);
  }
  GLIB_drawStringOnLine(&g_glib, line, 3, GLIB_ALIGN_LEFT, 5, 4, true);
#endif

  GLIB_drawLineH(&g_glib, 4, 46, 123);

  /* Cam bien 2: MAX31855K / MAX6675 (SPI) hoac DHT22 / IADC */
  if ((st->sensor_mask & SENSOR_MASK_S2) == 0U) {
    GLIB_drawStringOnLine(&g_glib, "S2:      OFF", 5, GLIB_ALIGN_LEFT, 5, 4, true);
    GLIB_drawStringOnLine(&g_glib, " Aux:    ---", 6, GLIB_ALIGN_LEFT, 5, 4, true);
  } else {
    int32_t t_abs = (s2->temp_x100 < 0) ? -s2->temp_x100 : s2->temp_x100;
    const char *sign = (s2->temp_x100 < 0) ? "-" : "";

    if (s2->mode == SENSOR2_MODE_MAX31855_SPI || s2->mode == SENSOR2_MODE_MAX6675_SPI) {
      if (s2->ok) {
        snprintf(line, sizeof(line), "S2(SPI): %s%ld.%02ld C",
                 sign, (long)(t_abs / 100), (long)(t_abs % 100));
      } else if (s2->err_code == S2_ERR_OPEN_TC) {
        snprintf(line, sizeof(line), "S2(SPI): OPEN TC");
      } else if (s2->err_code == S2_ERR_SHORT_GND) {
        snprintf(line, sizeof(line), "S2(SPI): SHRT GND");
      } else if (s2->err_code == S2_ERR_SHORT_VCC) {
        snprintf(line, sizeof(line), "S2(SPI): SHRT VCC");
      } else if (s2->err_code == S2_ERR_FRAME) {
        snprintf(line, sizeof(line), "S2(SPI): FRM ERR");
      } else {
        snprintf(line, sizeof(line), "S2(SPI): SPI ERR");
      }
      GLIB_drawStringOnLine(&g_glib, line, 5, GLIB_ALIGN_LEFT, 5, 4, true);

      if (s2->mode == SENSOR2_MODE_MAX31855_SPI &&
          s2->err_code != S2_ERR_SPI_NO_RESP &&
          s2->err_code != S2_ERR_FRAME) {
        int32_t a_abs = (s2->amb_temp_x100 < 0) ? -s2->amb_temp_x100 : s2->amb_temp_x100;
        const char *a_sign = (s2->amb_temp_x100 < 0) ? "-" : "";
        snprintf(line, sizeof(line), " Amb:    %s%ld.%02ld C",
                 a_sign, (long)(a_abs / 100), (long)(a_abs % 100));
      } else {
        snprintf(line, sizeof(line), " CS:PD02  Err:%lu", (unsigned long)s2->error_count);
      }
      GLIB_drawStringOnLine(&g_glib, line, 6, GLIB_ALIGN_LEFT, 5, 4, true);
    } else if (s2->mode == SENSOR2_MODE_DHT22_1WIRE) {
      if (s2->ok) {
        snprintf(line, sizeof(line), "S2(1W):  %s%ld.%02ld C",
                 sign, (long)(t_abs / 100), (long)(t_abs % 100));
        GLIB_drawStringOnLine(&g_glib, line, 5, GLIB_ALIGN_LEFT, 5, 4, true);
        snprintf(line, sizeof(line), "RH:      %u.%02u %%",
                 (unsigned int)(s2->aux_val / 100U), (unsigned int)(s2->aux_val % 100U));
        GLIB_drawStringOnLine(&g_glib, line, 6, GLIB_ALIGN_LEFT, 5, 4, true);
      } else {
        snprintf(line, sizeof(line), "S2(1W):  ERR (%u)", (unsigned int)s2->err_code);
        GLIB_drawStringOnLine(&g_glib, line, 5, GLIB_ALIGN_LEFT, 5, 4, true);
        snprintf(line, sizeof(line), "Pin:PD02 Err:%lu", (unsigned long)s2->error_count);
        GLIB_drawStringOnLine(&g_glib, line, 6, GLIB_ALIGN_LEFT, 5, 4, true);
      }
    } else if (s2->mode == SENSOR2_MODE_LM393_IADC) {
      snprintf(line, sizeof(line), "IADC:%s Err:%lu", s2->ok ? "OK" : "TIMEOUT",
               (unsigned long)s2->error_count);
      GLIB_drawStringOnLine(&g_glib, line, 5, GLIB_ALIGN_LEFT, 5, 4, true);
      if (s2->ok && s2->soil.calibrated) {
        snprintf(line, sizeof(line), "Moist:%u.%02u %% rel",
                 s2->soil.moisture_x100 / 100U, s2->soil.moisture_x100 % 100U);
      } else {
        snprintf(line, sizeof(line), "Moist: NOT CALIB");
      }
      GLIB_drawStringOnLine(&g_glib, line, 6, GLIB_ALIGN_LEFT, 5, 4, true);
    } else {
      snprintf(line, sizeof(line), "S2(ADC): %s%ld.%02ld C",
               sign, (long)(t_abs / 100), (long)(t_abs % 100));
      GLIB_drawStringOnLine(&g_glib, line, 5, GLIB_ALIGN_LEFT, 5, 4, true);
      snprintf(line, sizeof(line), "AVDD:    %4u mV", (unsigned int)s2->aux_val);
      GLIB_drawStringOnLine(&g_glib, line, 6, GLIB_ALIGN_LEFT, 5, 4, true);
    }
  }

  GLIB_drawLineH(&g_glib, 4, 77, 123);

  /* Thong tin chu ky lay mau, BLE ADV va trang thai */
  snprintf(line, sizeof(line), "T_smp: %5u ms", (unsigned int)st->sample_period_ms);
  GLIB_drawStringOnLine(&g_glib, line, 8, GLIB_ALIGN_LEFT, 5, 6, true);

  snprintf(line, sizeof(line), "BLE:%4ums  F:%s",
           (unsigned int)st->adv_period_ms, filter_short_name(st->filter_mode));
  GLIB_drawStringOnLine(&g_glib, line, 9, GLIB_ALIGN_LEFT, 5, 6, true);

  if (st->ble_status_code != 0U) {
    snprintf(line, sizeof(line), "BLE:E%04X #%04lu",
             (unsigned int)st->ble_status_code,
             (unsigned long)(st->seq % 10000UL));
  } else if (!st->ble_boot_seen) {
    snprintf(line, sizeof(line), "BLE:NOBT #%04lu",
             (unsigned long)(st->seq % 10000UL));
  } else {
    snprintf(line, sizeof(line), "BLE:OK %s #%04lu",
             st->uart_active ? "U" : " ",
             (unsigned long)(st->seq % 10000UL));
  }
  GLIB_drawStringOnLine(&g_glib, line, 10, GLIB_ALIGN_LEFT, 5, 6, true);

  DMD_updateDisplay();
}
