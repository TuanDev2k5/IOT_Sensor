#ifndef SENSOR2_DRIVER_H
#define SENSOR2_DRIVER_H

#include <stdint.h>
#include <stdbool.h>
#include "project_config.h"
#include "lm393_driver.h"

typedef enum {
  S2_ERR_NONE        = 0,
  S2_ERR_OPEN_TC     = 1, /* Dut / chua cam day nhiet ngau Type-K */
  S2_ERR_SHORT_GND   = 2, /* Cham GND tren day Type-K */
  S2_ERR_SHORT_VCC   = 3, /* Cham VCC tren day Type-K */
  S2_ERR_SPI_NO_RESP = 4, /* Khong phan hoi SPI (0x00000000 / 0xFFFFFFFF) */
  S2_ERR_FRAME       = 5, /* Loi bit du tru / frame SPI */
  S2_ERR_DISABLED    = 6, /* Cam bien bi tat qua sensor_mask */
  S2_ERR_TIMEOUT     = 7, /* Timeout (IADC / DHT22) */
  S2_ERR_CHECKSUM    = 8  /* Loi checksum (DHT22) */
} s2_err_t;

typedef struct {
  int32_t  temp_x100;     /* Nhiet do dau do (do C x 100, vi du 3245 = 32.45 C) */
  int32_t  amb_temp_x100; /* MAX31855: Nhiet do moi truong Cold-Junction (do C x 100) */
  uint16_t aux_val;       /* Mode 0: AVDD mV | Mode 1: RH*100 | Mode 2: (uint16_t)(int16_t)amb_temp_x100 */
  bool     ok;
  uint8_t  mode;          /* SENSOR2_MODE_* */
  uint8_t  err_code;      /* s2_err_t */
  uint32_t error_count;
  lm393_reading_t soil;  /* Only valid in SENSOR2_MODE_LM393_IADC */
} sensor2_data_t;

bool sensor2_init(void);
void sensor2_reset_filter(void);
bool sensor2_read(filter_mode_t filter_mode, sensor2_data_t *out);

#endif /* SENSOR2_DRIVER_H */
