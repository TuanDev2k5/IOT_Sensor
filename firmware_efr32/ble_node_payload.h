#ifndef BLE_NODE_PAYLOAD_H
#define BLE_NODE_PAYLOAD_H
#include <stdint.h>
#include <string.h>

/* Full 31-byte legacy advertisement; offsets are independent of C packing. */
static inline void ble_node_put_u16(uint8_t *p, uint16_t value)
{
  p[0] = (uint8_t)(value >> 8); p[1] = (uint8_t)value;
}
static inline void ble_node_encode(uint8_t packet[31], uint8_t id, uint8_t type,
                                   uint8_t flags, uint16_t seq, int32_t value,
                                   uint16_t auxiliary, uint16_t sample_ms,
                                   uint16_t adv_ms, const char name[6])
{
  memset(packet, 0, 31);
  packet[0] = 2; packet[1] = 1; packet[2] = 6;
  packet[3] = 19; packet[4] = 0xFF; packet[5] = 0xFF; packet[6] = 0x02;
  packet[7] = 3; packet[8] = id; packet[9] = type; packet[10] = flags;
  ble_node_put_u16(&packet[11], seq);
  uint32_t unsigned_value = (uint32_t)value;
  packet[13] = (uint8_t)(unsigned_value >> 24);
  packet[14] = (uint8_t)(unsigned_value >> 16);
  packet[15] = (uint8_t)(unsigned_value >> 8);
  packet[16] = (uint8_t)unsigned_value;
  ble_node_put_u16(&packet[17], auxiliary);
  ble_node_put_u16(&packet[19], sample_ms);
  ble_node_put_u16(&packet[21], adv_ms);
  packet[23] = 7; packet[24] = 9;
  memcpy(&packet[25], name, 6);
}
#endif
