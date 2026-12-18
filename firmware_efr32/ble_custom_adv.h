#ifndef BLE_CUSTOM_ADV_H
#define BLE_CUSTOM_ADV_H

#include <stdint.h>
#include <stdbool.h>
#include "sl_bt_api.h"
#include "project_config.h"

#if IOT_NODE_ID == 0
#define ADV_NAME_MAX_LEN  10U

typedef struct __attribute__((packed)) {
  /* 1. Flags (3 bytes) */
  uint8_t len_flags;
  uint8_t type_flags;
  uint8_t val_flags;

  /* 2. Manufacturer Specific Data (15 bytes: len=14, type=0xFF, CID=2B, payload=11B) */
  uint8_t len_manuf;
  uint8_t type_manuf;
  uint8_t company_lo;
  uint8_t company_hi;

  uint8_t version;            /* 0x02: BH1750 (Lux) + MAX31855K (Probe + Ambient) */
  uint8_t status_flags;       /* b0:s1_ok, b1:s2_ok, b2:s2_fault, b3:s1_sat, b4..5:filt, b6..7:s2_mode */
  uint8_t lux_val_hi;
  uint8_t lux_val_lo;
  uint8_t temp_x100_hi;
  uint8_t temp_x100_lo;
  uint8_t s2_aux_hi;          /* MAX31855: amb_x100 (int16) | DHT22: RH*100 | IADC: AVDD mV */
  uint8_t s2_aux_lo;
  uint8_t sample_period_100ms;
  uint8_t adv_period_100ms;
  uint8_t seq_low;

  /* 3. Complete Local Name (12 bytes: len=11, type=0x09, "IoT26_LUXT") */
  uint8_t len_name;
  uint8_t type_name;
  char    name[ADV_NAME_MAX_LEN];
} ble_adv_packet_t;

void ble_adv_build_packet(ble_adv_packet_t *pkt,
                          uint16_t lux_val,
                          int16_t temp_x100,
                          uint16_t s2_aux,
                          uint8_t status_flags,
                          uint16_t sample_period_ms,
                          uint16_t adv_period_ms,
                          uint8_t seq_low);
#else
#define ADV_NAME_MAX_LEN 6U
typedef struct { uint8_t data[31]; } ble_adv_packet_t;
void ble_adv_build_node_packet(ble_adv_packet_t *pkt, int32_t value,
                              uint16_t auxiliary, uint8_t flags, uint16_t seq,
                              uint16_t sample_ms, uint16_t adv_ms);
#endif

sl_status_t ble_adv_start_custom(uint8_t adv_handle, uint16_t adv_period_ms, const ble_adv_packet_t *pkt);
sl_status_t ble_adv_update_custom(uint8_t adv_handle, const ble_adv_packet_t *pkt);
sl_status_t ble_adv_reconfigure_interval(uint8_t adv_handle, uint16_t adv_period_ms, const ble_adv_packet_t *pkt);

#endif /* BLE_CUSTOM_ADV_H */
