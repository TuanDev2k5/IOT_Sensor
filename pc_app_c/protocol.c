#include "protocol.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>

static bool node_number(const char *text, int64_t min, int64_t max, int64_t *out)
{
  char *end;
  if (!text || !*text || (*text != '-' && (*text < '0' || *text > '9'))) return false;
  errno = 0;
  long long value = strtoll(text, &end, 10);
  if (errno || *end || value < min || value > max) return false;
  *out = (int64_t)value;
  return true;
}

static bool parse_node(char *body, proto_node_t *n)
{
  const char *keys[] = {"id", "type", "seq", "value", "aux", "ok", "err", "do", "soil_pct", "period", "adv", "filt", "mask"};
  const int64_t mins[] = {1,1,0,INT32_MIN,0,0,0,0,-1,200,100,0,0};
  const int64_t maxs[] = {3,3,UINT32_MAX,INT32_MAX,65535,1,255,1,10000,10000,10000,3,3};
  int64_t values[13] = {0};
  unsigned seen = 0;
  char *token = strtok(body, ",");
  while (token) {
    char *eq = strchr(token, '=');
    if (!eq) return false;
    *eq++ = '\0';
    int index = -1;
    for (int i = 0; i < 13; i++) if (strcmp(token, keys[i]) == 0) { index = i; break; }
    if (index < 0 || (seen & (1U << index)) || !node_number(eq, mins[index], maxs[index], &values[index])) return false;
    seen |= 1U << index;
    token = strtok(NULL, ",");
  }
  if (seen != ((1U << 13) - 1U) || values[0] != values[1]) return false;
  if (values[5]) {
    if (values[1] == 1 && (values[3] < 0 || values[3] > 65535)) return false;
    if (values[1] == 2 && (values[3] < -20000 || values[3] > 135000)) return false;
    if (values[1] == 3 && (values[3] < 0 || values[3] > 4095)) return false;
  }
  n->id = (uint8_t)values[0]; n->sensor_type = (uint8_t)values[1];
  n->seq = (uint32_t)values[2]; n->value = (int32_t)values[3]; n->aux = (uint16_t)values[4];
  n->ok = (uint8_t)values[5]; n->err = (uint8_t)values[6]; n->digital = (uint8_t)values[7];
  n->soil_pct_x100 = (int32_t)values[8]; n->period_ms = (uint16_t)values[9];
  n->adv_ms = (uint16_t)values[10]; n->filt = (uint8_t)values[11]; n->mask = (uint8_t)values[12];
  return true;
}

uint16_t proto_crc16_ccitt(const uint8_t *data, size_t len)
{
  uint16_t crc = 0xFFFFU;
  for (size_t i = 0; i < len; i++) {
    crc ^= (uint16_t)data[i] << 8;
    for (int b = 0; b < 8; b++) {
      if ((crc & 0x8000U) != 0U) {
        crc = (uint16_t)((crc << 1) ^ 0x1021U);
      } else {
        crc <<= 1;
      }
    }
  }
  return crc;
}

static bool parse_hex4(const char *s, uint16_t *out)
{
  if (!s || strlen(s) < 4) return false;
  uint16_t v = 0;
  for (int i = 0; i < 4; i++) {
    char c = s[i];
    uint16_t nib = 0;
    if (c >= '0' && c <= '9') nib = (uint16_t)(c - '0');
    else if (c >= 'A' && c <= 'F') nib = (uint16_t)(c - 'A' + 10);
    else if (c >= 'a' && c <= 'f') nib = (uint16_t)(c - 'a' + 10);
    else return false;
    v = (uint16_t)((v << 4) | nib);
  }
  *out = v;
  return true;
}

static int frame_body(char *out, size_t out_sz, const char *body)
{
  uint16_t crc = proto_crc16_ccitt((const uint8_t *)body, strlen(body));
  return snprintf(out, out_sz, "$%s*%04X\r\n", body, (unsigned int)crc);
}

int proto_build_cfg(char *out, size_t out_sz, uint16_t period_ms, uint16_t adv_ms, uint8_t filt, uint8_t mask)
{
  char body[128];
  snprintf(body, sizeof(body),
           "CFG,period=%u,adv=%u,filt=%u,mask=%u",
           (unsigned int)period_ms,
           (unsigned int)adv_ms,
           (unsigned int)filt,
           (unsigned int)mask);
  return frame_body(out, out_sz, body);
}

int proto_build_getcfg(char *out, size_t out_sz)
{
  return frame_body(out, out_sz, "GETCFG");
}

int proto_build_ping(char *out, size_t out_sz)
{
  return frame_body(out, out_sz, "PING");
}

proto_parse_result_t proto_parse_line(const char *line, proto_msg_t *msg)
{
  if (!line || !msg) return PROTO_ERR_FORMAT;
  memset(msg, 0, sizeof(*msg));

  size_t raw_len = strlen(line);
  if (raw_len < 7 || line[0] != '$') {
    return PROTO_ERR_FORMAT;
  }

  char buf[512];
  if (raw_len >= sizeof(buf)) {
    return PROTO_ERR_FORMAT;
  }
  strcpy(buf, line);

  /* Cat \r \n o cuoi */
  while (raw_len > 0 && (buf[raw_len - 1] == '\r' || buf[raw_len - 1] == '\n')) {
    buf[--raw_len] = '\0';
  }

  char *star = strchr(buf + 1, '*');
  if (!star || strlen(star + 1) != 4) {
    return PROTO_ERR_FORMAT;
  }

  *star = '\0';
  uint16_t rx_crc = 0;
  if (!parse_hex4(star + 1, &rx_crc)) {
    return PROTO_ERR_FORMAT;
  }

  const char *body = buf + 1;
  uint16_t calc_crc = proto_crc16_ccitt((const uint8_t *)body, strlen(body));
  if (calc_crc != rx_crc) {
    msg->type = PROTO_ERR_CRC;
    return PROTO_ERR_CRC;
  }

  char work[512];
  strncpy(work, body, sizeof(work) - 1);
  work[sizeof(work) - 1] = '\0';

  if (strncmp(work, "NODE,", 5) == 0) {
    if (!parse_node(work + 5, &msg->node)) return PROTO_ERR_FORMAT;
    msg->type = PROTO_MSG_NODE;
    return PROTO_MSG_NODE;
  }

  if (strncmp(work, "DATA,", 5) == 0) {
    char *tok = strtok(work + 5, ",");
    while (tok) {
      if (strncmp(tok, "seq=", 4) == 0) msg->data.seq = (uint32_t)strtoul(tok + 4, NULL, 10);
      else if (strncmp(tok, "lux=", 4) == 0) msg->data.lux = (uint16_t)strtoul(tok + 4, NULL, 10);
      else if (strncmp(tok, "lux_raw=", 8) == 0) msg->data.lux_raw = (uint16_t)strtoul(tok + 8, NULL, 10);
      else if (strncmp(tok, "dist=", 5) == 0) msg->data.lux = (uint16_t)strtoul(tok + 5, NULL, 10);
      else if (strncmp(tok, "dist_raw=", 9) == 0) msg->data.lux_raw = (uint16_t)strtoul(tok + 9, NULL, 10);
      else if (strncmp(tok, "s1_ok=", 6) == 0) msg->data.s1_ok = (uint8_t)strtoul(tok + 6, NULL, 10);
      else if (strncmp(tok, "s1_st=", 6) == 0) msg->data.s1_st = (uint8_t)strtoul(tok + 6, NULL, 10);
      else if (strncmp(tok, "temp=", 5) == 0) msg->data.temp_x100 = (int32_t)strtol(tok + 5, NULL, 10);
      else if (strncmp(tok, "amb=", 4) == 0) msg->data.amb_x100 = (int32_t)strtol(tok + 4, NULL, 10);
      else if (strncmp(tok, "s2_aux=", 7) == 0) msg->data.s2_aux = (uint16_t)strtoul(tok + 7, NULL, 10);
      else if (strncmp(tok, "s2_ok=", 6) == 0) msg->data.s2_ok = (uint8_t)strtoul(tok + 6, NULL, 10);
      else if (strncmp(tok, "s2_mode=", 8) == 0) msg->data.s2_mode = (uint8_t)strtoul(tok + 8, NULL, 10);
      else if (strncmp(tok, "s2_err=", 7) == 0) msg->data.s2_err = (uint8_t)strtoul(tok + 7, NULL, 10);
      else if (strncmp(tok, "period=", 7) == 0) msg->data.period_ms = (uint16_t)strtoul(tok + 7, NULL, 10);
      else if (strncmp(tok, "adv=", 4) == 0) msg->data.adv_ms = (uint16_t)strtoul(tok + 4, NULL, 10);
      else if (strncmp(tok, "filt=", 5) == 0) msg->data.filt = (uint8_t)strtoul(tok + 5, NULL, 10);
      else if (strncmp(tok, "mask=", 5) == 0) msg->data.mask = (uint8_t)strtoul(tok + 5, NULL, 10);
      tok = strtok(NULL, ",");
    }
    msg->type = PROTO_MSG_DATA;
    return PROTO_MSG_DATA;
  }

  if (strncmp(work, "ACK,", 4) == 0) {
    char *tok = strtok(work + 4, ",");
    while (tok) {
      if (strncmp(tok, "period=", 7) == 0) msg->ack.period_ms = (uint16_t)strtoul(tok + 7, NULL, 10);
      else if (strncmp(tok, "adv=", 4) == 0) msg->ack.adv_ms = (uint16_t)strtoul(tok + 4, NULL, 10);
      else if (strncmp(tok, "filt=", 5) == 0) msg->ack.filt = (uint8_t)strtoul(tok + 5, NULL, 10);
      else if (strncmp(tok, "mask=", 5) == 0) msg->ack.mask = (uint8_t)strtoul(tok + 5, NULL, 10);
      else if (strncmp(tok, "s2_mode=", 8) == 0) msg->ack.s2_mode = (uint8_t)strtoul(tok + 8, NULL, 10);
      tok = strtok(NULL, ",");
    }
    msg->type = PROTO_MSG_ACK;
    return PROTO_MSG_ACK;
  }

  if (strncmp(work, "ERR,", 4) == 0) {
    char *code = strstr(work + 4, "code=");
    if (code) {
      snprintf(msg->err.code, sizeof(msg->err.code), "%.31s", code + 5);
    } else {
      snprintf(msg->err.code, sizeof(msg->err.code), "%.31s", work + 4);
    }
    msg->type = PROTO_MSG_ERR;
    return PROTO_MSG_ERR;
  }

  return PROTO_ERR_FORMAT;
}
