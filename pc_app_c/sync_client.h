#ifndef SYNC_CLIENT_H
#define SYNC_CLIENT_H

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include "protocol.h"

typedef struct {
  char server_url[256];
  char api_key[128];
  char device_id[64];
  char device_name[64];
  char queue_file[260];
} sync_config_t;

typedef struct {
  uint32_t synced_count;
  uint32_t pending_count;
  uint32_t retry_count;
  bool     server_online;
  int      last_http_status;
  char     last_error[128];
} sync_stats_t;

void sync_load_config(const char *ini_path, sync_config_t *cfg);
void sync_client_start(const sync_config_t *cfg, HWND notify_hwnd, UINT msg_sync_update);
void sync_client_update_config(const sync_config_t *cfg);
void sync_client_stop(void);

void sync_client_enqueue_reading(const proto_data_t *d);
bool sync_client_enqueue_node(const proto_node_t *node);
void sync_client_trigger_now(void);
void sync_client_post_config_log(uint16_t period_ms, uint16_t adv_ms, uint8_t filt, uint8_t mask, bool ack_ok);
bool sync_client_query_analytics(char *out_buf, size_t out_sz);
bool sync_client_query_health(char *out_buf, size_t out_sz);
void sync_client_get_stats(sync_stats_t *out);

#endif /* SYNC_CLIENT_H */
