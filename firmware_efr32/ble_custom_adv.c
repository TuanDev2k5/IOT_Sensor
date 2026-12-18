#include "ble_custom_adv.h"
#include <string.h>
#include "ble_node_payload.h"

static uint32_t clamp_adv_units(uint16_t adv_period_ms)
{
  if (adv_period_ms < MIN_ADV_PERIOD_MS) {
    adv_period_ms = MIN_ADV_PERIOD_MS;
  } else if (adv_period_ms > MAX_ADV_PERIOD_MS) {
    adv_period_ms = MAX_ADV_PERIOD_MS;
  }
  /* BLE stack don vi = 0.625 ms => interval_units = ms * 1.6 */
  uint32_t units = ((uint32_t)adv_period_ms * 16U) / 10U;
  if (units < 32U) {
    units = 32U; /* Toi thieu 20 ms theo BLE spec */
  }
  return units;
}

#if IOT_NODE_ID == 0
static uint8_t clamp_100ms(uint16_t ms)
{
  uint32_t v = (ms + 50U) / 100U;
  if (v == 0U) {
    v = 1U;
  }
  if (v > 255U) {
    v = 255U;
  }
  return (uint8_t)v;
}

void ble_adv_build_packet(ble_adv_packet_t *pkt,
                          uint16_t lux_val,
                          int16_t temp_x100,
                          uint16_t s2_aux,
                          uint8_t status_flags,
                          uint16_t sample_period_ms,
                          uint16_t adv_period_ms,
                          uint8_t seq_low)
{
  if (pkt == NULL) {
    return;
  }

  memset(pkt, 0, sizeof(*pkt));

  /* Flags AD */
  pkt->len_flags  = 0x02U;
  pkt->type_flags = 0x01U;
  pkt->val_flags  = 0x06U;

  /* Manufacturer Specific Data AD (tong 15 byte; length field = 14) */
  pkt->len_manuf  = 14U;
  pkt->type_manuf = 0xFFU;
  pkt->company_lo = (uint8_t)(BLE_ADV_COMPANY_ID & 0xFFU);
  pkt->company_hi = (uint8_t)((BLE_ADV_COMPANY_ID >> 8) & 0xFFU);

  pkt->version             = 0x02U;
  pkt->status_flags        = status_flags;
  pkt->lux_val_hi          = (uint8_t)((lux_val >> 8) & 0xFFU);
  pkt->lux_val_lo          = (uint8_t)(lux_val & 0xFFU);
  pkt->temp_x100_hi        = (uint8_t)(((uint16_t)temp_x100 >> 8) & 0xFFU);
  pkt->temp_x100_lo        = (uint8_t)((uint16_t)temp_x100 & 0xFFU);
  pkt->s2_aux_hi           = (uint8_t)((s2_aux >> 8) & 0xFFU);
  pkt->s2_aux_lo           = (uint8_t)(s2_aux & 0xFFU);
  pkt->sample_period_100ms = clamp_100ms(sample_period_ms);
  pkt->adv_period_100ms    = clamp_100ms(adv_period_ms);
  pkt->seq_low             = seq_low;

  /* Complete Local Name AD ("IoT26_LUXT" = 10 ky tu -> 30 bytes tong cong <= 31 bytes) */
  size_t name_len = strlen(DEVICE_BLE_NAME);
  if (name_len > ADV_NAME_MAX_LEN) {
    name_len = ADV_NAME_MAX_LEN;
  }
  pkt->len_name  = (uint8_t)(1U + name_len);
  pkt->type_name = 0x09U;
  memcpy(pkt->name, DEVICE_BLE_NAME, name_len);
}
#else
void ble_adv_build_node_packet(ble_adv_packet_t *pkt, int32_t value,
                              uint16_t auxiliary, uint8_t flags, uint16_t seq,
                              uint16_t sample_ms, uint16_t adv_ms)
{
  if (pkt == NULL) return;
  ble_node_encode(pkt->data, IOT_NODE_ID, NODE_SENSOR_TYPE, flags, seq, value,
                  auxiliary, sample_ms, adv_ms, DEVICE_BLE_NAME);
}
_Static_assert(sizeof(ble_adv_packet_t) == 31, "Legacy advertising size");
#endif

static sl_status_t set_scan_response_name(uint8_t adv_handle)
{
  uint8_t rsp[2 + ADV_NAME_MAX_LEN];
  size_t name_len = strlen(DEVICE_BLE_NAME);
  if (name_len > ADV_NAME_MAX_LEN) {
    name_len = ADV_NAME_MAX_LEN;
  }
  rsp[0] = (uint8_t)(1U + name_len);
  rsp[1] = 0x09U;
  memcpy(&rsp[2], DEVICE_BLE_NAME, name_len);
  return sl_bt_legacy_advertiser_set_data(adv_handle,
                                          sl_bt_advertiser_scan_response_packet,
                                          2U + name_len,
                                          rsp);
}

sl_status_t ble_adv_start_custom(uint8_t adv_handle, uint16_t adv_period_ms, const ble_adv_packet_t *pkt)
{
  if (adv_handle == 0xFFU || pkt == NULL) {
    return SL_STATUS_INVALID_PARAMETER;
  }

  uint32_t units = clamp_adv_units(adv_period_ms);
  sl_status_t sc = sl_bt_advertiser_set_timing(adv_handle, units, units, 0, 0);
  if (sc != SL_STATUS_OK) {
    return sc;
  }

#if IOT_NODE_ID != 0
  int16_t selected_power;
  sc = sl_bt_advertiser_set_tx_power(adv_handle, NODE_ADV_TX_POWER_X10_DBM, &selected_power);
  if (sc != SL_STATUS_OK) return sc;
#endif

  sc = sl_bt_advertiser_set_channel_map(adv_handle, 7);
  if (sc != SL_STATUS_OK) {
    return sc;
  }

  sc = sl_bt_legacy_advertiser_set_data(adv_handle,
                                        sl_bt_advertiser_advertising_data_packet,
                                        sizeof(*pkt),
                                        (const uint8_t *)pkt);
  if (sc != SL_STATUS_OK) {
    return sc;
  }

  sc = set_scan_response_name(adv_handle);
  if (sc != SL_STATUS_OK) {
    return sc;
  }

#if IOT_NODE_ID == 0
  return sl_bt_legacy_advertiser_start(adv_handle, sl_bt_legacy_advertiser_connectable);
#else
  return sl_bt_legacy_advertiser_start(adv_handle, sl_bt_legacy_advertiser_non_connectable);
#endif
}

sl_status_t ble_adv_update_custom(uint8_t adv_handle, const ble_adv_packet_t *pkt)
{
  if (adv_handle == 0xFFU || pkt == NULL) {
    return SL_STATUS_INVALID_PARAMETER;
  }
  return sl_bt_legacy_advertiser_set_data(adv_handle,
                                          sl_bt_advertiser_advertising_data_packet,
                                          sizeof(*pkt),
                                          (const uint8_t *)pkt);
}

sl_status_t ble_adv_reconfigure_interval(uint8_t adv_handle, uint16_t adv_period_ms, const ble_adv_packet_t *pkt)
{
  if (adv_handle == 0xFFU || pkt == NULL) {
    return SL_STATUS_INVALID_PARAMETER;
  }
  (void)sl_bt_advertiser_stop(adv_handle);
  return ble_adv_start_custom(adv_handle, adv_period_ms, pkt);
}
