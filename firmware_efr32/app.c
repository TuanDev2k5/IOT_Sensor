#include "em_common.h"
#include "app_assert.h"
#include "app_timer.h"
#include "sl_bluetooth.h"
#include "gatt_db.h"
#include "em_cmu.h"

#include "app.h"
#include "project_config.h"
#include "bh1750_driver.h"
#include "sensor2_driver.h"
#include "lcd_display.h"
#include "ble_custom_adv.h"
#include "uart_protocol.h"

#include <string.h>

/* Trang thai cau hinh he thong */
static uint16_t      g_sample_period_ms = DEFAULT_SAMPLE_PERIOD_MS;
static uint16_t      g_adv_period_ms    = DEFAULT_ADV_PERIOD_MS;
static filter_mode_t g_filter_mode      = FILTER_MOVING_AVG;
static uint8_t       g_sensor_mask      = DEFAULT_SENSOR_MASK;

/* Du lieu cam bien moi nhat */
static bh1750_reading_t  g_s1_data;
static sensor2_data_t    g_s2_data;
static uint32_t          g_seq         = 0;
static bool              g_uart_seen   = false;

/* BLE Advertising */
static uint8_t           g_adv_handle    = 0xFFU;
static bool              g_ble_ready     = false;
static bool              g_ble_boot_seen = false;
static sl_status_t       g_ble_last_sc   = SL_STATUS_OK;
static ble_adv_packet_t  g_adv_pkt;

/* Timer lay mau dinh ky (khong block tac vu chinh) */
static app_timer_t       g_sample_timer;
static volatile bool     g_sample_due  = false;

/* Watchdog boot BLE: neu stack khong boot trong BLE_BOOT_WATCHDOG_MS thi tu
 * xoa vung NVM3 va reset (xem project_config.h). */
static app_timer_t       g_ble_watchdog;
static volatile bool     g_ble_watchdog_due = false;
static bool              g_ble_recovery_attempted = false;

static void sample_timer_cb(app_timer_t *timer, void *data)
{
  (void)timer;
  (void)data;
  g_sample_due = true;
}

static void ble_watchdog_cb(app_timer_t *timer, void *data)
{
  (void)timer;
  (void)data;
  g_ble_watchdog_due = true;
}

static void restart_sample_timer(uint16_t period_ms)
{
  (void)app_timer_stop(&g_sample_timer);
  sl_status_t sc = app_timer_start(&g_sample_timer,
                                   period_ms,
                                   sample_timer_cb,
                                   NULL,
                                   true);
  app_assert_status(sc);
}

#if IOT_NODE_ID == 0
static uint8_t build_ble_status_flags(void)
{
  uint8_t flags = 0U;
  if ((g_sensor_mask & SENSOR_MASK_S1) != 0U && g_s1_data.status == BH1750_OK) {
    flags |= 0x01U;
  }
  if ((g_sensor_mask & SENSOR_MASK_S2) != 0U && g_s2_data.ok) {
    flags |= 0x02U;
  }
  if (g_s2_data.err_code != S2_ERR_NONE && g_s2_data.err_code != S2_ERR_DISABLED) {
    flags |= 0x04U;
  }
  if (g_s1_data.status == BH1750_SATURATED) {
    flags |= 0x08U;
  }
  flags |= (uint8_t)(((uint8_t)g_filter_mode & 0x03U) << 4);
  flags |= (uint8_t)(((uint8_t)g_s2_data.mode & 0x03U) << 6);
  return flags;
}

static int16_t clamp_temp_ble(int32_t temp_x100)
{
  if (temp_x100 > 32767) {
    return 32767;
  }
  if (temp_x100 < -32768) {
    return -32768;
  }
  return (int16_t)temp_x100;
}
#endif

static void build_current_ble_packet(void)
{
#if IOT_NODE_ID == 0
  uint16_t lux_ble  = (g_s1_data.status == BH1750_OK || g_s1_data.status == BH1750_SATURATED)
                      ? g_s1_data.filtered_lux : 0xFFFFU;
  int16_t  temp_ble = clamp_temp_ble(g_s2_data.temp_x100);
  uint16_t aux_ble  = g_s2_data.aux_val;

  ble_adv_build_packet(&g_adv_pkt,
                       lux_ble,
                       temp_ble,
                       aux_ble,
                       build_ble_status_flags(),
                       g_sample_period_ms,
                       g_adv_period_ms,
                       (uint8_t)(g_seq & 0xFFU));
#else
  int32_t value = 0;
  uint16_t auxiliary = 0;
  uint8_t flags = 0;
#if IOT_NODE_ID == 1
  if ((g_sensor_mask & SENSOR_MASK_S1) != 0U
      && (g_s1_data.status == BH1750_OK || g_s1_data.status == BH1750_SATURATED)) {
    flags = 1U; value = g_s1_data.filtered_lux;
  }
#elif IOT_NODE_ID == 2
  if ((g_sensor_mask & SENSOR_MASK_S2) != 0U) {
    flags = g_s2_data.ok ? 1U : 0U;
    value = g_s2_data.temp_x100;
    auxiliary = (uint16_t)(int16_t)g_s2_data.amb_temp_x100;
  }
#else
  if ((g_sensor_mask & SENSOR_MASK_S2) != 0U) {
    flags = (g_s2_data.ok ? 1U : 0U) | ((g_s2_data.soil.digital_level & 1U) << 1);
    value = g_s2_data.soil.raw; auxiliary = g_s2_data.soil.millivolts;
  }
#endif
  ble_adv_build_node_packet(&g_adv_pkt, value, auxiliary, flags, (uint16_t)g_seq,
                            g_sample_period_ms, g_adv_period_ms);
#endif
}

static void refresh_ble_payload(bool restart_interval)
{
  build_current_ble_packet();
  if (!g_ble_ready || g_adv_handle == 0xFFU) {
    return;
  }

  if (restart_interval) {
    g_ble_last_sc = ble_adv_reconfigure_interval(g_adv_handle, g_adv_period_ms, &g_adv_pkt);
  } else {
    g_ble_last_sc = ble_adv_update_custom(g_adv_handle, &g_adv_pkt);
  }
}

static void refresh_lcd(void)
{
  lcd_status_t st = {
    .sample_period_ms = g_sample_period_ms,
    .adv_period_ms    = g_adv_period_ms,
    .filter_mode      = g_filter_mode,
    .sensor_mask      = g_sensor_mask,
    .seq              = g_seq,
    .uart_active      = g_uart_seen,
    .ble_boot_seen    = g_ble_boot_seen,
    .ble_status_code  = (uint16_t)g_ble_last_sc
  };
  lcd_display_render(&g_s1_data, &g_s2_data, &st);
}

static void start_ble_adv_flow(void)
{
  bd_addr address;
  uint8_t address_type = 0;
  uint8_t system_id[8];

  if (sl_bt_system_get_identity_address(&address, &address_type) == SL_STATUS_OK) {
    system_id[0] = address.addr[5];
    system_id[1] = address.addr[4];
    system_id[2] = address.addr[3];
    system_id[3] = 0xFFU;
    system_id[4] = 0xFEU;
    system_id[5] = address.addr[2];
    system_id[6] = address.addr[1];
    system_id[7] = address.addr[0];
    (void)sl_bt_gatt_server_write_attribute_value(gattdb_system_id,
                                                   0,
                                                   sizeof(system_id),
                                                   system_id);
  }

  (void)sl_bt_gatt_server_write_attribute_value(gattdb_device_name,
                                                 0,
                                                 strlen(DEVICE_BLE_NAME),
                                                 (const uint8_t *)DEVICE_BLE_NAME);

  if (g_adv_handle == 0xFFU) {
    g_ble_last_sc = sl_bt_advertiser_create_set(&g_adv_handle);
    if (g_ble_last_sc != SL_STATUS_OK) {
      g_ble_ready = false;
      return;
    }
  }

  build_current_ble_packet();
  g_ble_last_sc = ble_adv_start_custom(g_adv_handle, g_adv_period_ms, &g_adv_pkt);
  g_ble_ready = (g_ble_last_sc == SL_STATUS_OK);
}

/* Xoa toan bo vung NVM3 bang trang thai MSC truc tiep (cung cach Commander da
 * lam thu cong). Cac hang so thanh ghi nam trong device header (efr32mg21_msc.h)
 * qua em_common.h -> em_device.h, khong can component emlib_msc. */
static void nvm3_recovery_erase_region(void)
{
  uint32_t page;
  uint32_t timeout;

  CMU_ClockEnable(cmuClock_MSC, true);
  MSC->LOCK = MSC_LOCK_LOCKKEY_UNLOCK;
  MSC->WRITECTRL_SET = MSC_WRITECTRL_WREN;

  for (page = NVM3_RECOVERY_BASE_ADDR;
       page < (NVM3_RECOVERY_BASE_ADDR + NVM3_RECOVERY_SIZE_BYTES);
       page += FLASH_PAGE_SIZE) {
    MSC->ADDRB = page;
    MSC->WRITECMD = MSC_WRITECMD_ERASEPAGE;
    timeout = 0;
    while ((MSC->STATUS & (MSC_STATUS_BUSY | MSC_STATUS_PENDING)) != 0U) {
      if (++timeout > 20000000U) {
        break; /* Safety: reboot anyway after the timeout. */
      }
    }
  }

  MSC->WRITECTRL_CLR = MSC_WRITECTRL_WREN;
}

/* Goi khi watchdog boot BLE het han: xac dinh stack co song khong truoc khi
 * xoa NVM3. Chi mot lan phuc hoi moi lan boot de tranh vong lap reset. */
static void ble_boot_recovery_check(void)
{
  bd_addr address;
  uint8_t address_type = 0;

  if (g_ble_boot_seen) {
    /* Stack da boot: neu advertising tung loi thi thu lai ngay. */
    if (!g_ble_ready) {
      start_ble_adv_flow();
      refresh_lcd();
    }
    return;
  }

  if (sl_bt_system_get_identity_address(&address, &address_type) == SL_STATUS_OK) {
    /* Stack song nhung su kien boot bi lo: khoi dong advertising truc tiep. */
    g_ble_boot_seen = true;
    start_ble_adv_flow();
    refresh_lcd();
    return;
  }

  if (g_ble_recovery_attempted) {
    return;
  }
  g_ble_recovery_attempted = true;

  /* Bluetooth khong the boot (thuong do vung NVM3 bi hong metadata sau khi doi
   * may chu USB / cap nguon lai): xoa NVM3 va reset; lan boot ke tiep stack tu
   * format lai. LCD van hien BLE:NOBT trong khoang 4-5 giay truoc khi reset. */
  nvm3_recovery_erase_region();
  NVIC_SystemReset();
}

static void execute_sample_cycle(void)
{
  g_seq++;

  if ((g_sensor_mask & SENSOR_MASK_S1) != 0U) {
    (void)bh1750_read(g_filter_mode, &g_s1_data);
  } else {
    g_s1_data.status       = BH1750_DISABLED;
    g_s1_data.filtered_lux = 0U;
    g_s1_data.raw_lux      = 0U;
  }

  if ((g_sensor_mask & SENSOR_MASK_S2) != 0U) {
    (void)sensor2_read(g_filter_mode, &g_s2_data);
  } else {
    g_s2_data.ok       = false;
    g_s2_data.err_code = S2_ERR_DISABLED;
  }

  /* Neu stack da boot nhung advertising tung loi truoc do thi thu lai. */
  if (g_ble_boot_seen && !g_ble_ready) {
    start_ble_adv_flow();
  }

  refresh_ble_payload(false);
  refresh_lcd();

  uart_protocol_send_data(g_seq,
                          &g_s1_data,
                          &g_s2_data,
                          g_sample_period_ms,
                          g_adv_period_ms,
                          g_filter_mode,
                          g_sensor_mask);
}

static void handle_uart_commands(void)
{
  uart_cfg_update_t cfg;
  uart_cmd_type_t cmd = uart_protocol_poll(&cfg);

  if (cmd == UART_CMD_NONE) {
    return;
  }

  g_uart_seen = true;

  if (cmd == UART_CMD_ERR_CRC) {
    uart_protocol_send_err("BAD_CRC");
    return;
  }
  if (cmd == UART_CMD_ERR_FORMAT) {
    uart_protocol_send_err("BAD_FRAME");
    return;
  }

  if (cmd == UART_CMD_GETCFG || cmd == UART_CMD_PING) {
    uart_protocol_send_ack(g_sample_period_ms,
                           g_adv_period_ms,
                           g_filter_mode,
                           g_sensor_mask,
                           (uint8_t)SENSOR2_MODE);
    return;
  }

  if (cmd == UART_CMD_CFG) {
    bool period_changed = false;
    bool adv_changed    = false;

    if (cfg.has_period && cfg.sample_period_ms != g_sample_period_ms) {
      g_sample_period_ms = cfg.sample_period_ms;
      period_changed = true;
    }
    if (cfg.has_adv && cfg.adv_period_ms != g_adv_period_ms) {
      g_adv_period_ms = cfg.adv_period_ms;
      adv_changed = true;
    }
    if (cfg.has_filt && (filter_mode_t)cfg.filter_mode != g_filter_mode) {
      g_filter_mode = (filter_mode_t)cfg.filter_mode;
      bh1750_reset_filter();
      sensor2_reset_filter();
    }
    if (cfg.has_mask) {
      g_sensor_mask = cfg.sensor_mask & NODE_ALLOWED_SENSOR_MASK;
    }

    if (period_changed) {
      restart_sample_timer(g_sample_period_ms);
    }

    refresh_lcd();
    refresh_ble_payload(adv_changed);

    uart_protocol_send_ack(g_sample_period_ms,
                           g_adv_period_ms,
                           g_filter_mode,
                           g_sensor_mask,
                           (uint8_t)SENSOR2_MODE);
  }
}

void app_init(void)
{
  memset(&g_s1_data, 0, sizeof(g_s1_data));
  memset(&g_s2_data, 0, sizeof(g_s2_data));
  g_s2_data.mode = (uint8_t)SENSOR2_MODE;

  uart_protocol_init();
  (void)lcd_display_init();
  g_s1_data.status = BH1750_DISABLED;
  g_s2_data.err_code = S2_ERR_DISABLED;
  if ((g_sensor_mask & SENSOR_MASK_S1) != 0U) (void)bh1750_init();
  if ((g_sensor_mask & SENSOR_MASK_S2) != 0U) (void)sensor2_init();

  /* Lay mau dau tien ngay khi khoi dong */
  g_sample_due = true;
  restart_sample_timer(g_sample_period_ms);

  /* Watchdog boot BLE: neu stack khong boot, tu phuc hoi vung NVM3 (one-shot). */
  (void)app_timer_start(&g_ble_watchdog,
                        BLE_BOOT_WATCHDOG_MS,
                        ble_watchdog_cb,
                        NULL,
                        false);
}

void app_process_action(void)
{
  handle_uart_commands();

  if (g_ble_watchdog_due) {
    g_ble_watchdog_due = false;
    ble_boot_recovery_check();
  }

  if (g_sample_due) {
    g_sample_due = false;
    execute_sample_cycle();
  }
}

void sl_bt_on_event(sl_bt_msg_t *evt)
{
  switch (SL_BT_MSG_ID(evt->header)) {
    case sl_bt_evt_system_boot_id:
      (void)app_timer_stop(&g_ble_watchdog);
      g_ble_boot_seen = true;
      start_ble_adv_flow();
      refresh_lcd();
      break;

    case sl_bt_evt_connection_opened_id:
      break;

    case sl_bt_evt_connection_closed_id:
      /* Khoi dong lai goi quang ba tuy chinh sau khi ngat ket noi BLE */
      g_ble_last_sc = ble_adv_start_custom(g_adv_handle, g_adv_period_ms, &g_adv_pkt);
      refresh_lcd();
      break;

    case sl_bt_evt_system_error_id:
      /* Loi stack luc dang chay: reset de boot lai sach; neu NVM3 hong thi
       * watchdog boot se tu phuc hoi o lan boot ke tiep. */
      NVIC_SystemReset();
      break;

    default:
      break;
  }
}
