#ifndef LM393_DRIVER_H
#define LM393_DRIVER_H
#include <stdint.h>
#include <stdbool.h>

typedef struct {
  uint16_t raw;             /* Mean of 16 independent 12-bit conversions */
  uint16_t millivolts;      /* Estimate based on configured AVDD */
  uint16_t moisture_x100;   /* Relative 0..10000, valid only if calibrated */
  uint8_t digital_level;   /* Raw DO, no assumed wet/dry polarity */
  bool ok;                /* ADC conversion succeeded; cannot detect unplugged AO */
  bool calibrated;
} lm393_reading_t;

/* Implementation is in sensor2_driver.c, selected by SENSOR2_MODE_LM393_IADC.
 * Keeping the existing build unit avoids changing generated Studio makefiles. */
bool lm393_init(void);
bool lm393_read(lm393_reading_t *out);

static inline uint16_t lm393_raw_to_mv(uint16_t raw, uint16_t reference_mv)
{
  if (raw > 4095U) raw = 4095U;
  return (uint16_t)(((uint32_t)raw * reference_mv + 2047U) / 4095U);
}

/* Supports both directions of the sensor characteristic; rejects near-equal endpoints. */
static inline bool lm393_relative_x100(uint16_t raw, uint16_t dry, uint16_t wet,
                                      uint16_t *out)
{
  int32_t span = (int32_t)dry - wet;
  if (out == 0 || raw > 4095U || dry > 4095U || wet > 4095U
      || (span > -100 && span < 100)) return false;
  int32_t relative = ((int32_t)dry - raw) * 10000L / span;
  if (relative < 0) relative = 0;
  if (relative > 10000) relative = 10000;
  *out = (uint16_t)relative;
  return true;
}
#endif
