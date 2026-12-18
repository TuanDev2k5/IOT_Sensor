#include "uart_protocol.h"
#include "sl_iostream.h"
#include "sl_iostream_init_usart_instances.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RX_LINE_BUF_SIZE  160U
#define TX_FRAME_BUF_SIZE 256U

static char g_rx_buf[RX_LINE_BUF_SIZE];
static uint16_t g_rx_len = 0;

uint16_t uart_crc16_ccitt(const uint8_t *data, uint16_t len)
{
  uint16_t crc = 0xFFFFU;
  for (uint16_t i = 0; i < len; i++) {
    crc ^= (uint16_t)data[i] << 8;
    for (uint8_t b = 0; b < 8U; b++) {
      if ((crc & 0x8000U) != 0U) {
        crc = (uint16_t)((crc << 1) ^ 0x1021U);
      } else {
        crc <<= 1;
      }
    }
  }
  return crc;
}

static bool parse_hex_u16(const char *s, uint16_t *out)
{
  if (s == NULL || strlen(s) < 4U) {
    return false;
  }
  uint16_t val = 0;
  for (uint8_t i = 0; i < 4U; i++) {
    char c = s[i];
    uint16_t nib = 0;
    if (c >= '0' && c <= '9') {
      nib = (uint16_t)(c - '0');
    } else if (c >= 'A' && c <= 'F') {
      nib = (uint16_t)(c - 'A' + 10);
    } else if (c >= 'a' && c <= 'f') {
      nib = (uint16_t)(c - 'a' + 10);
    } else {
      return false;
    }
    val = (uint16_t)((val << 4) | nib);
  }
  *out = val;
  return true;
}

static void send_framed(const char *body)
{
  static char tx_buf[TX_FRAME_BUF_SIZE];
  uint16_t body_len = (uint16_t)strlen(body);
  uint16_t crc = uart_crc16_ccitt((const uint8_t *)body, body_len);

  int total = snprintf(tx_buf, sizeof(tx_buf), "$%s*%04X\r\n", body, (unsigned int)crc);
  if (total > 0 && (size_t)total < sizeof(tx_buf)) {
    (void)sl_iostream_write(sl_iostream_vcom_handle, tx_buf, (size_t)total);
  }
}

static uart_cmd_type_t parse_frame(char *line, uart_cfg_update_t *cfg_out)
{
  if (line[0] != '$') {
    return UART_CMD_ERR_FORMAT;
  }

  char *star = strchr(line + 1, '*');
  if (star == NULL || strlen(star + 1) < 4U) {
    return UART_CMD_ERR_FORMAT;
  }

  *star = '\0';
  uint16_t rx_crc = 0;
  if (!parse_hex_u16(star + 1, &rx_crc)) {
    return UART_CMD_ERR_FORMAT;
  }

  const char *body = line + 1;
  uint16_t calc_crc = uart_crc16_ccitt((const uint8_t *)body, (uint16_t)strlen(body));
  if (calc_crc != rx_crc) {
    return UART_CMD_ERR_CRC;
  }

  if (strcmp(body, "GETCFG") == 0) {
    return UART_CMD_GETCFG;
  }
  if (strcmp(body, "PING") == 0) {
    return UART_CMD_PING;
  }

  if (strncmp(body, "CFG,", 4) == 0) {
    memset(cfg_out, 0, sizeof(*cfg_out));
    char work[RX_LINE_BUF_SIZE];
    strncpy(work, body + 4, sizeof(work) - 1U);
    work[sizeof(work) - 1U] = '\0';

    char *tok = strtok(work, ",");
    while (tok != NULL) {
      if (strncmp(tok, "period=", 7) == 0) {
        long v = strtol(tok + 7, NULL, 10);
        if (v < (long)MIN_SAMPLE_PERIOD_MS) v = (long)MIN_SAMPLE_PERIOD_MS;
        if (v > (long)MAX_SAMPLE_PERIOD_MS) v = (long)MAX_SAMPLE_PERIOD_MS;
        cfg_out->has_period = true;
        cfg_out->sample_period_ms = (uint16_t)v;
      } else if (strncmp(tok, "adv=", 4) == 0) {
        long v = strtol(tok + 4, NULL, 10);
        if (v < (long)MIN_ADV_PERIOD_MS) v = (long)MIN_ADV_PERIOD_MS;
        if (v > (long)MAX_ADV_PERIOD_MS) v = (long)MAX_ADV_PERIOD_MS;
        cfg_out->has_adv = true;
        cfg_out->adv_period_ms = (uint16_t)v;
      } else if (strncmp(tok, "filt=", 5) == 0) {
        long v = strtol(tok + 5, NULL, 10);
        if (v >= 0 && v <= 3) {
          cfg_out->has_filt = true;
          cfg_out->filter_mode = (uint8_t)v;
        }
      } else if (strncmp(tok, "mask=", 5) == 0) {
        long v = strtol(tok + 5, NULL, 10);
        if (v >= 1 && v <= 3) {
          cfg_out->has_mask = true;
          cfg_out->sensor_mask = (uint8_t)v;
        }
      }
      tok = strtok(NULL, ",");
    }
    return UART_CMD_CFG;
  }

  return UART_CMD_ERR_FORMAT;
}

void uart_protocol_init(void)
{
  memset(g_rx_buf, 0, sizeof(g_rx_buf));
  g_rx_len = 0;
}

uart_cmd_type_t uart_protocol_poll(uart_cfg_update_t *cfg_out)
{
  uint8_t chunk[32];
  size_t bytes_read = 0;

  sl_status_t sc = sl_iostream_read(sl_iostream_vcom_handle, chunk, sizeof(chunk), &bytes_read);
  if (sc != SL_STATUS_OK && sc != SL_STATUS_EMPTY) {
    return UART_CMD_NONE;
  }
  if (bytes_read == 0U) {
    return UART_CMD_NONE;
  }

  uart_cmd_type_t result = UART_CMD_NONE;

  for (size_t i = 0; i < bytes_read; i++) {
    char c = (char)chunk[i];
    if (c == '\r') {
      continue;
    }
    if (c == '\n') {
      if (g_rx_len > 0U) {
        g_rx_buf[g_rx_len] = '\0';
        result = parse_frame(g_rx_buf, cfg_out);
        g_rx_len = 0;
        if (result != UART_CMD_NONE) {
          return result;
        }
      }
    } else if (c == '$') {
      /* Dong bo lai dau khung neu dang do dang khung loi */
      g_rx_buf[0] = '$';
      g_rx_len = 1U;
    } else {
      if (g_rx_len < (RX_LINE_BUF_SIZE - 1U)) {
        g_rx_buf[g_rx_len++] = c;
      } else {
        g_rx_len = 0;
      }
    }
  }
  return result;
}

void uart_protocol_send_data(uint32_t seq,
                             const bh1750_reading_t *s1,
                             const sensor2_data_t *s2,
                             uint16_t sample_period_ms,
                             uint16_t adv_period_ms,
                             filter_mode_t filter_mode,
                             uint8_t sensor_mask)
{
  static char body[220];
#if IOT_NODE_ID != 0
  (void)s1; (void)s2;
  int32_t value = 0;
  uint16_t auxiliary = 0;
  uint8_t ok = 0, err = 0, digital = 0;
  int32_t relative = -1;
#if IOT_NODE_ID == 1
  value = s1->filtered_lux;
  ok = (sensor_mask & SENSOR_MASK_S1) != 0U
       && (s1->status == BH1750_OK || s1->status == BH1750_SATURATED);
  err = (uint8_t)s1->status;
#elif IOT_NODE_ID == 2
  value = s2->temp_x100; auxiliary = s2->aux_val;
  ok = (sensor_mask & SENSOR_MASK_S2) != 0U && s2->ok;
  err = s2->err_code;
#else
  value = s2->soil.raw; auxiliary = s2->soil.millivolts;
  ok = (sensor_mask & SENSOR_MASK_S2) != 0U && s2->ok;
  err = s2->err_code; digital = s2->soil.digital_level;
  if (ok && s2->soil.calibrated) relative = s2->soil.moisture_x100;
#endif
  snprintf(body, sizeof(body),
           "NODE,id=%u,type=%u,seq=%lu,value=%ld,aux=%u,ok=%u,err=%u,do=%u,soil_pct=%ld,"
           "period=%u,adv=%u,filt=%u,mask=%u",
           IOT_NODE_ID, NODE_SENSOR_TYPE, (unsigned long)seq, (long)value,
           auxiliary, ok, err, digital, (long)relative,
           sample_period_ms, adv_period_ms, (unsigned int)filter_mode, sensor_mask);
#else
  uint16_t lux       = (s1 != NULL) ? s1->filtered_lux : 0U;
  uint16_t lux_raw   = (s1 != NULL) ? s1->raw_lux : 0U;
  uint8_t  s1_ok     = (s1 != NULL && s1->status == BH1750_OK) ? 1U : 0U;
  uint8_t  s1_st     = (s1 != NULL) ? (uint8_t)s1->status : (uint8_t)BH1750_DISABLED;
  int32_t  temp_x100 = (s2 != NULL) ? s2->temp_x100 : 0;
  int32_t  amb_x100  = (s2 != NULL) ? s2->amb_temp_x100 : 0;
  uint16_t s2_aux    = (s2 != NULL) ? s2->aux_val : 0U;
  uint8_t  s2_ok     = (s2 != NULL && s2->ok) ? 1U : 0U;
  uint8_t  s2_mode   = (s2 != NULL) ? s2->mode : (uint8_t)SENSOR2_MODE;
  uint8_t  s2_err    = (s2 != NULL) ? s2->err_code : (uint8_t)S2_ERR_DISABLED;

  snprintf(body, sizeof(body),
           "DATA,seq=%lu,lux=%u,lux_raw=%u,s1_ok=%u,s1_st=%u,"
           "temp=%ld,amb=%ld,s2_aux=%u,s2_ok=%u,s2_mode=%u,s2_err=%u,"
           "period=%u,adv=%u,filt=%u,mask=%u",
           (unsigned long)seq,
           (unsigned int)lux,
           (unsigned int)lux_raw,
           (unsigned int)s1_ok,
           (unsigned int)s1_st,
           (long)temp_x100,
           (long)amb_x100,
           (unsigned int)s2_aux,
           (unsigned int)s2_ok,
           (unsigned int)s2_mode,
           (unsigned int)s2_err,
           (unsigned int)sample_period_ms,
           (unsigned int)adv_period_ms,
           (unsigned int)filter_mode,
           (unsigned int)sensor_mask);
#endif

  send_framed(body);
}

void uart_protocol_send_ack(uint16_t sample_period_ms,
                            uint16_t adv_period_ms,
                            filter_mode_t filter_mode,
                            uint8_t sensor_mask,
                            uint8_t s2_mode)
{
  static char body[128];
  snprintf(body, sizeof(body),
           "ACK,period=%u,adv=%u,filt=%u,mask=%u,s2_mode=%u",
           (unsigned int)sample_period_ms,
           (unsigned int)adv_period_ms,
           (unsigned int)filter_mode,
           (unsigned int)sensor_mask,
           (unsigned int)s2_mode);
  send_framed(body);
}

void uart_protocol_send_err(const char *err_code)
{
  static char body[64];
  snprintf(body, sizeof(body), "ERR,code=%s", (err_code != NULL) ? err_code : "UNKNOWN");
  send_framed(body);
}
