#ifndef BH1750_DRIVER_H
#define BH1750_DRIVER_H

#include <stdint.h>
#include <stdbool.h>
#include "project_config.h"

typedef enum {
  BH1750_OK        = 0,
  BH1750_I2C_ERR   = 1,
  BH1750_SATURATED = 2,
  BH1750_DISABLED  = 3
} bh1750_status_t;

typedef struct {
  uint16_t        raw_lux;
  uint16_t        filtered_lux;
  uint16_t        raw_counts;
  bh1750_status_t status;
  uint8_t         active_addr;
  uint32_t        error_count;
} bh1750_reading_t;

bool bh1750_init(void);
void bh1750_reset_filter(void);
bh1750_status_t bh1750_read(filter_mode_t filter_mode, bh1750_reading_t *out);

#endif /* BH1750_DRIVER_H */
