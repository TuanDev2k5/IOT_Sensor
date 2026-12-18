#ifndef UART_PROTOCOL_H
#define UART_PROTOCOL_H

#include <stdint.h>
#include <stdbool.h>
#include "bh1750_driver.h"
#include "sensor2_driver.h"
#include "project_config.h"

typedef struct {
  bool     has_period;
  uint16_t sample_period_ms;
  bool     has_adv;
  uint16_t adv_period_ms;
  bool     has_filt;
  uint8_t  filter_mode;
  bool     has_mask;
  uint8_t  sensor_mask;
} uart_cfg_update_t;

typedef enum {
  UART_CMD_NONE = 0,
  UART_CMD_CFG,
  UART_CMD_GETCFG,
  UART_CMD_PING,
  UART_CMD_ERR_CRC,
  UART_CMD_ERR_FORMAT
} uart_cmd_type_t;

uint16_t uart_crc16_ccitt(const uint8_t *data, uint16_t len);
void uart_protocol_init(void);
uart_cmd_type_t uart_protocol_poll(uart_cfg_update_t *cfg_out);

void uart_protocol_send_data(uint32_t seq,
                             const bh1750_reading_t *s1,
                             const sensor2_data_t *s2,
                             uint16_t sample_period_ms,
                             uint16_t adv_period_ms,
                             filter_mode_t filter_mode,
                             uint8_t sensor_mask);

void uart_protocol_send_ack(uint16_t sample_period_ms,
                            uint16_t adv_period_ms,
                            filter_mode_t filter_mode,
                            uint8_t sensor_mask,
                            uint8_t s2_mode);

void uart_protocol_send_err(const char *err_code);

#endif /* UART_PROTOCOL_H */
