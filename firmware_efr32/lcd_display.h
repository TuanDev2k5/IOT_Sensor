#ifndef LCD_DISPLAY_H
#define LCD_DISPLAY_H

#include <stdint.h>
#include <stdbool.h>
#include "bh1750_driver.h"
#include "sensor2_driver.h"
#include "project_config.h"

typedef struct {
  uint16_t      sample_period_ms;
  uint16_t      adv_period_ms;
  filter_mode_t filter_mode;
  uint8_t       sensor_mask;
  uint32_t      seq;
  bool          uart_active;
  bool          ble_boot_seen;
  uint16_t      ble_status_code;
} lcd_status_t;

bool lcd_display_init(void);
void lcd_display_render(const bh1750_reading_t *s1,
                        const sensor2_data_t *s2,
                        const lcd_status_t *st);

#endif /* LCD_DISPLAY_H */
