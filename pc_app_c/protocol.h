#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

typedef enum {
  PROTO_MSG_DATA = 0,
  PROTO_MSG_NODE,
  PROTO_MSG_ACK,
  PROTO_MSG_ERR,
  PROTO_ERR_CRC,
  PROTO_ERR_FORMAT
} proto_parse_result_t;

typedef struct {
  uint32_t seq;
  uint16_t lux;
  uint16_t lux_raw;
  uint8_t  s1_ok;
  uint8_t  s1_st;
  int32_t  temp_x100;
  int32_t  amb_x100;
  uint16_t s2_aux;
  uint8_t  s2_ok;
  uint8_t  s2_mode;
  uint8_t  s2_err;
  uint16_t period_ms;
  uint16_t adv_ms;
  uint8_t  filt;
  uint8_t  mask;
} proto_data_t;

typedef struct {
  uint8_t id, sensor_type, ok, err, digital;
  uint32_t seq;
  int32_t value;
  uint16_t aux;
  int32_t soil_pct_x100; /* -1 means uncalibrated */
  uint16_t period_ms, adv_ms;
  uint8_t filt, mask;
} proto_node_t;

typedef struct {
  uint16_t period_ms;
  uint16_t adv_ms;
  uint8_t  filt;
  uint8_t  mask;
  uint8_t  s2_mode;
} proto_ack_t;

typedef struct {
  char code[32];
} proto_err_t;

typedef struct {
  proto_parse_result_t type;
  proto_data_t data;
  proto_node_t node;
  proto_ack_t  ack;
  proto_err_t  err;
} proto_msg_t;

uint16_t proto_crc16_ccitt(const uint8_t *data, size_t len);
int proto_build_cfg(char *out, size_t out_sz, uint16_t period_ms, uint16_t adv_ms, uint8_t filt, uint8_t mask);
int proto_build_getcfg(char *out, size_t out_sz);
int proto_build_ping(char *out, size_t out_sz);
proto_parse_result_t proto_parse_line(const char *line, proto_msg_t *msg);

#endif /* PROTOCOL_H */
