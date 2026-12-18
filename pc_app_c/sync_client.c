#include "sync_client.h"
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "node_json.h"

typedef struct {
  sync_config_t    cfg;
  sync_stats_t     stats;
  CRITICAL_SECTION lock;
  HANDLE           hWakeEvent;
  HANDLE           hThread;
  volatile bool    running;
  HWND             notifyHwnd;
  UINT             msgNotify;
  uint64_t         event_counter;
} sync_ctx_t;

static sync_ctx_t g_sync;

static void get_iso8601_utc(char *buf, size_t sz, uint64_t *epoch_ms_out)
{
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  ULARGE_INTEGER uli;
  uli.LowPart  = ft.dwLowDateTime;
  uli.HighPart = ft.dwHighDateTime;
  /* Epoch Unix (1970-01-01) trong don vi 100ns ke tu 1601-01-01 */
  const uint64_t EPOCH_DIFF = 116444736000000000ULL;
  uint64_t ms = (uli.QuadPart >= EPOCH_DIFF) ? ((uli.QuadPart - EPOCH_DIFF) / 10000ULL) : 0ULL;
  if (epoch_ms_out) *epoch_ms_out = ms;

  SYSTEMTIME st;
  FileTimeToSystemTime(&ft, &st);
  snprintf(buf, sz, "%04u-%02u-%02uT%02u:%02u:%02u.%03uZ",
           (unsigned)(st.wYear % 10000U), (unsigned)(st.wMonth % 100U), (unsigned)(st.wDay % 100U),
           (unsigned)(st.wHour % 100U), (unsigned)(st.wMinute % 100U), (unsigned)(st.wSecond % 100U),
           (unsigned)(st.wMilliseconds % 1000U));
}

static bool parse_url(const char *url, bool *use_https, char *host, size_t host_sz,
                      INTERNET_PORT *port, char *base_path, size_t path_sz)
{
  const char *p = url;
  *use_https = false;
  *port = 80;
  base_path[0] = '\0';

  if (strncmp(p, "https://", 8) == 0) {
    *use_https = true;
    *port = 443;
    p += 8;
  } else if (strncmp(p, "http://", 7) == 0) {
    *use_https = false;
    *port = 80;
    p += 7;
  } else {
    return false;
  }

  const char *slash = strchr(p, '/');
  size_t host_len = slash ? (size_t)(slash - p) : strlen(p);
  if (host_len == 0 || host_len >= host_sz) return false;

  char host_port[256];
  memcpy(host_port, p, host_len);
  host_port[host_len] = '\0';

  char *colon = strchr(host_port, ':');
  if (colon) {
    *colon = '\0';
    int pnum = atoi(colon + 1);
    if (pnum > 0 && pnum <= 65535) *port = (INTERNET_PORT)pnum;
  }
  snprintf(host, host_sz, "%s", host_port);

  if (slash) {
    snprintf(base_path, path_sz, "%s", slash);
    size_t blen = strlen(base_path);
    while (blen > 0 && base_path[blen - 1] == '/') {
      base_path[--blen] = '\0';
    }
  }
  return true;
}

static int http_request(const sync_config_t *cfg,
                        const char *method,
                        const char *endpoint,
                        const char *body_json,
                        char *resp_buf,
                        size_t resp_sz)
{
  bool use_https = false;
  char host[256] = { 0 };
  char base_path[128] = { 0 };
  INTERNET_PORT port = 80;

  if (!parse_url(cfg->server_url, &use_https, host, sizeof(host), &port, base_path, sizeof(base_path))) {
    return -1;
  }

  char full_path[256];
  snprintf(full_path, sizeof(full_path), "%s%s", base_path, endpoint);

  WCHAR w_host[256], w_path[256], w_method[16], w_headers[320];
  MultiByteToWideChar(CP_UTF8, 0, host, -1, w_host, 256);
  MultiByteToWideChar(CP_UTF8, 0, full_path, -1, w_path, 256);
  MultiByteToWideChar(CP_UTF8, 0, method, -1, w_method, 16);

  char headers_mb[320];
  snprintf(headers_mb, sizeof(headers_mb),
           "Content-Type: application/json\r\nX-API-Key: %s\r\n", cfg->api_key);
  MultiByteToWideChar(CP_UTF8, 0, headers_mb, -1, w_headers, 320);

  HINTERNET hSession = WinHttpOpen(L"DoAn2026_C_Client/1.0",
                                   WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                   WINHTTP_NO_PROXY_NAME,
                                   WINHTTP_NO_PROXY_BYPASS, 0);
  if (!hSession) return -2;

  WinHttpSetTimeouts(hSession, 2000, 2500, 3000, 3000);

  HINTERNET hConnect = WinHttpConnect(hSession, w_host, port, 0);
  if (!hConnect) {
    WinHttpCloseHandle(hSession);
    return -3;
  }

  DWORD flags = use_https ? WINHTTP_FLAG_SECURE : 0;
  HINTERNET hRequest = WinHttpOpenRequest(hConnect, w_method, w_path,
                                          NULL, WINHTTP_NO_REFERER,
                                          WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  if (!hRequest) {
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return -4;
  }

  DWORD body_len = body_json ? (DWORD)strlen(body_json) : 0;
  BOOL ok = WinHttpSendRequest(hRequest,
                               w_headers,
                               (DWORD)-1L,
                               (LPVOID)body_json,
                               body_len,
                               body_len,
                               0);
  int status_code = -5;
  if (ok && WinHttpReceiveResponse(hRequest, NULL)) {
    DWORD dwStatus = 0;
    DWORD dwSize = sizeof(dwStatus);
    if (WinHttpQueryHeaders(hRequest,
                            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX,
                            &dwStatus, &dwSize, WINHTTP_NO_HEADER_INDEX)) {
      status_code = (int)dwStatus;
    }

    if (resp_buf && resp_sz > 1) {
      size_t total = 0;
      DWORD avail = 0;
      while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0 && total < resp_sz - 1) {
        DWORD to_read = avail;
        if (to_read > (DWORD)(resp_sz - 1 - total)) {
          to_read = (DWORD)(resp_sz - 1 - total);
        }
        DWORD did_read = 0;
        if (WinHttpReadData(hRequest, resp_buf + total, to_read, &did_read) && did_read > 0) {
          total += did_read;
        } else {
          break;
        }
      }
      resp_buf[total] = '\0';
    }
  }

  WinHttpCloseHandle(hRequest);
  WinHttpCloseHandle(hConnect);
  WinHttpCloseHandle(hSession);
  return status_code;
}

static uint32_t count_queue_lines_locked(const char *path)
{
  FILE *f = fopen(path, "r");
  if (!f) return 0;
  uint32_t count = 0;
  char line[1024];
  while (fgets(line, sizeof(line), f)) {
    if (strlen(line) > 5) count++;
  }
  fclose(f);
  return count;
}

static int flush_queue_batch(void)
{
  char lines[20][768];
  int batch_count = 0;
  bool node_batch = false;
  char queue_path[260];
  sync_config_t cfg_copy;

  EnterCriticalSection(&g_sync.lock);
  cfg_copy = g_sync.cfg;
  snprintf(queue_path, sizeof(queue_path), "%s", g_sync.cfg.queue_file);

  FILE *f = fopen(queue_path, "r");
  if (!f) {
    g_sync.stats.pending_count = 0;
    LeaveCriticalSection(&g_sync.lock);
    return 0;
  }

  char tmp[768];
  while (batch_count < 20 && fgets(tmp, sizeof(tmp), f)) {
    size_t len = strlen(tmp);
    while (len > 0 && (tmp[len - 1] == '\r' || tmp[len - 1] == '\n')) {
      tmp[--len] = '\0';
    }
    if (len > 5) {
      bool is_node = strstr(tmp, "\"node_id\":") != NULL;
      if (batch_count == 0) node_batch = is_node;
      else if (node_batch != is_node) break;
      snprintf(lines[batch_count], sizeof(lines[batch_count]), "%s", tmp);
      batch_count++;
    }
  }
  fclose(f);
  LeaveCriticalSection(&g_sync.lock);

  if (batch_count == 0) {
    return 0;
  }

  /* Tao payload {"readings":[...]} */
  char *payload = (char *)malloc(20 * 800 + 64);
  if (!payload) return -1;

  size_t pos = 0;
  pos += (size_t)snprintf(payload + pos, 32, "{\"readings\":[");
  for (int i = 0; i < batch_count; i++) {
    pos += (size_t)snprintf(payload + pos, 800, "%s%s", (i > 0) ? "," : "", lines[i]);
  }
  snprintf(payload + pos, 16, "]}");

  char resp[512] = { 0 };
  int status = http_request(&cfg_copy, "POST", node_batch ? "/api/v1/cau2/readings" : "/api/v1/readings", payload, resp, sizeof(resp));
  free(payload);

  /* A 2xx with rejected rows is not permission to delete queued observations. */
  char *rejected = strstr(resp, "\"rejected\"");
  bool accepted = status >= 200 && status < 300;
  if (accepted && rejected) {
    char *colon = strchr(rejected, ':');
    if (!colon || strtol(colon+1,NULL,10) != 0) accepted = false;
  } else if (accepted) accepted = false;

  EnterCriticalSection(&g_sync.lock);
  g_sync.stats.last_http_status = status;

  if (accepted) {
    /* Xoa N dong dau da gui khoi queue_file */
    char tmp_path[280];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", queue_path);
    FILE *fin = fopen(queue_path, "r");
    FILE *fout = fopen(tmp_path, "w");
    uint32_t remaining = 0;

    bool committed = false;
    if (fin && fout) {
      int skipped = 0;
      char buf[1024];
      while (fgets(buf, sizeof(buf), fin)) {
        if (strlen(buf) <= 5) continue;
        if (skipped < batch_count) {
          skipped++;
        } else {
          fputs(buf, fout);
          remaining++;
        }
      }
      bool io_ok = !ferror(fin) && !ferror(fout);
      if (fclose(fin) != 0) io_ok = false;
      if (fclose(fout) != 0) io_ok = false;
      if (io_ok) committed = MoveFileExA(tmp_path, queue_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    } else {
      if (fin) fclose(fin);
      if (fout) fclose(fout);
    }

    if (committed) {
      g_sync.stats.synced_count += (uint32_t)batch_count;
      g_sync.stats.pending_count = remaining;
    } else {
      accepted = false;
      g_sync.stats.retry_count++;
      snprintf(g_sync.stats.last_error,sizeof(g_sync.stats.last_error),"Khong thay duoc queue tren dia; giu de retry (server chong trung).");
    }
    g_sync.stats.server_online = true;
    if (committed) g_sync.stats.last_error[0] = '\0';
  } else {
    g_sync.stats.retry_count++;
    g_sync.stats.server_online = false;
    snprintf(g_sync.stats.last_error, sizeof(g_sync.stats.last_error),
             "DB HTTP %d: %s (giu queue de retry)", status,
             status == 404 && node_batch ? "Can restart backend ban moi cho $NODE" : "kiem tra server/API key/du lieu");
  }
  LeaveCriticalSection(&g_sync.lock);

  if (g_sync.notifyHwnd) {
    PostMessageA(g_sync.notifyHwnd, g_sync.msgNotify, 0, 0);
  }
  return accepted ? batch_count : -1;
}

static DWORD WINAPI sync_worker_thread(LPVOID param)
{
  (void)param;
  while (g_sync.running) {
    WaitForSingleObject(g_sync.hWakeEvent, 4000);
    if (!g_sync.running) break;

    /* Day het hang doi neu server dang online */
    while (g_sync.running) {
      int sent = flush_queue_batch();
      if (sent <= 0) {
        break;
      }
    }
  }
  return 0;
}

void sync_load_config(const char *ini_path, sync_config_t *cfg)
{
  snprintf(cfg->server_url, sizeof(cfg->server_url), "http://127.0.0.1:8080");
  cfg->api_key[0] = 0;
  snprintf(cfg->device_id, sizeof(cfg->device_id), "EFR32_NODE_01");
  snprintf(cfg->device_name, sizeof(cfg->device_name), "IoT26_VL53");
  snprintf(cfg->queue_file, sizeof(cfg->queue_file), "offline_queue.jsonl");

  FILE *f = fopen(ini_path, "r");
  if (!f) return;

  char line[512];
  while (fgets(line, sizeof(line), f)) {
    size_t len = strlen(line);
    while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n' || line[len - 1] == ' ')) {
      line[--len] = '\0';
    }
    if (line[0] == '\0' || line[0] == '[' || line[0] == '#' || line[0] == ';') continue;

    char *eq = strchr(line, '=');
    if (!eq) continue;
    *eq = '\0';
    const char *k = line;
    const char *v = eq + 1;
    if (strcmp(k, "url") == 0) snprintf(cfg->server_url, sizeof(cfg->server_url), "%s", v);
    else if (strcmp(k, "api_key") == 0) snprintf(cfg->api_key, sizeof(cfg->api_key), "%s", v);
    else if (strcmp(k, "device_id") == 0) snprintf(cfg->device_id, sizeof(cfg->device_id), "%s", v);
    else if (strcmp(k, "device_name") == 0) snprintf(cfg->device_name, sizeof(cfg->device_name), "%s", v);
    else if (strcmp(k, "offline_queue") == 0) snprintf(cfg->queue_file, sizeof(cfg->queue_file), "%s", v);
  }
  fclose(f);
}

void sync_client_start(const sync_config_t *cfg, HWND notify_hwnd, UINT msg_sync_update)
{
  memset(&g_sync, 0, sizeof(g_sync));
  InitializeCriticalSection(&g_sync.lock);
  g_sync.cfg        = *cfg;
  g_sync.notifyHwnd = notify_hwnd;
  g_sync.msgNotify  = msg_sync_update;
  g_sync.running    = true;
  g_sync.hWakeEvent = CreateEventA(NULL, FALSE, TRUE, NULL);

  EnterCriticalSection(&g_sync.lock);
  g_sync.stats.pending_count = count_queue_lines_locked(g_sync.cfg.queue_file);
  LeaveCriticalSection(&g_sync.lock);

  g_sync.hThread = CreateThread(NULL, 0, sync_worker_thread, NULL, 0, NULL);
}

void sync_client_update_config(const sync_config_t *cfg)
{
  EnterCriticalSection(&g_sync.lock);
  snprintf(g_sync.cfg.server_url, sizeof(g_sync.cfg.server_url), "%s", cfg->server_url);
  snprintf(g_sync.cfg.api_key, sizeof(g_sync.cfg.api_key), "%s", cfg->api_key);
  LeaveCriticalSection(&g_sync.lock);
  SetEvent(g_sync.hWakeEvent);
}

void sync_client_stop(void)
{
  g_sync.running = false;
  if (g_sync.hWakeEvent) SetEvent(g_sync.hWakeEvent);
  if (g_sync.hThread) {
    WaitForSingleObject(g_sync.hThread, INFINITE);
    CloseHandle(g_sync.hThread);
    g_sync.hThread = NULL;
  }
  if (g_sync.hWakeEvent) {
    CloseHandle(g_sync.hWakeEvent);
    g_sync.hWakeEvent = NULL;
  }
  DeleteCriticalSection(&g_sync.lock);
}

void sync_client_enqueue_reading(const proto_data_t *d)
{
  if (!d) return;

  char iso_ts[40];
  uint64_t epoch_ms = 0;
  get_iso8601_utc(iso_ts, sizeof(iso_ts), &epoch_ms);

  double temp_c = (double)d->temp_x100 / 100.0;
  double amb_c  = (double)d->amb_x100 / 100.0;

  EnterCriticalSection(&g_sync.lock);
  g_sync.event_counter++;
  uint64_t ev_seq = g_sync.event_counter;

  char json_line[768];
  snprintf(json_line, sizeof(json_line),
           "{\"device_id\":\"%s\",\"device_name\":\"%s\","
           "\"client_event_id\":\"%s_%llu_%lu_%llu\","
           "\"recorded_at\":\"%s\",\"seq\":%lu,"
           "\"lux\":%u,\"lux_raw\":%u,\"s1_ok\":%u,\"s1_status\":%u,"
           "\"temp_c\":%.2f,\"amb_temp_c\":%.2f,\"s2_aux\":%u,\"s2_ok\":%u,\"s2_mode\":%u,\"s2_err\":%u,"
           "\"sample_period_ms\":%u,\"adv_period_ms\":%u,\"filter_mode\":%u,\"sensor_mask\":%u}",
           g_sync.cfg.device_id,
           g_sync.cfg.device_name,
           g_sync.cfg.device_id,
           (unsigned long long)epoch_ms,
           (unsigned long)d->seq,
           (unsigned long long)ev_seq,
           iso_ts,
           (unsigned long)d->seq,
           (unsigned int)d->lux,
           (unsigned int)d->lux_raw,
           (unsigned int)d->s1_ok,
           (unsigned int)d->s1_st,
           temp_c,
           amb_c,
           (unsigned int)d->s2_aux,
           (unsigned int)d->s2_ok,
           (unsigned int)d->s2_mode,
           (unsigned int)d->s2_err,
           (unsigned int)d->period_ms,
           (unsigned int)d->adv_ms,
           (unsigned int)d->filt,
           (unsigned int)d->mask);

  FILE *f = fopen(g_sync.cfg.queue_file, "a");
  if (f) {
    fprintf(f, "%s\n", json_line);
    fclose(f);
    g_sync.stats.pending_count++;
  }
  LeaveCriticalSection(&g_sync.lock);

  SetEvent(g_sync.hWakeEvent);
}

void sync_client_trigger_now(void)
{
  SetEvent(g_sync.hWakeEvent);
}

bool sync_client_enqueue_node(const proto_node_t *node)
{
  if (!node) return false;
  char utc[40], event[128], json[768];
  uint64_t epoch;
  get_iso8601_utc(utc,sizeof(utc),&epoch);
  EnterCriticalSection(&g_sync.lock);
  snprintf(event,sizeof(event),"pc_%lu_%llu_%llu_%u_%lu",(unsigned long)GetCurrentProcessId(),
    (unsigned long long)epoch,(unsigned long long)++g_sync.event_counter,node->id,(unsigned long)node->seq);
  int len = node_json(json,sizeof(json),node,event,utc);
  bool ok = false;
  if (len > 0 && (size_t)len < sizeof(json)) {
    FILE *f = fopen(g_sync.cfg.queue_file,"a");
    if (f) {
      bool wrote = fprintf(f,"%s\n",json) > 0;
      ok = fclose(f) == 0 && wrote;
      if (ok) g_sync.stats.pending_count++;
    }
  }
  LeaveCriticalSection(&g_sync.lock);
  if (ok) SetEvent(g_sync.hWakeEvent);
  return ok;
}

void sync_client_post_config_log(uint16_t period_ms, uint16_t adv_ms, uint8_t filt, uint8_t mask, bool ack_ok)
{
  char iso_ts[40];
  get_iso8601_utc(iso_ts, sizeof(iso_ts), NULL);

  sync_config_t cfg_copy;
  EnterCriticalSection(&g_sync.lock);
  cfg_copy = g_sync.cfg;
  LeaveCriticalSection(&g_sync.lock);

  char body[384];
  snprintf(body, sizeof(body),
           "{\"device_id\":\"%s\",\"changed_at\":\"%s\","
           "\"sample_period_ms\":%u,\"adv_period_ms\":%u,"
           "\"filter_mode\":%u,\"sensor_mask\":%u,\"ack_ok\":%d}",
           cfg_copy.device_id,
           iso_ts,
           (unsigned int)period_ms,
           (unsigned int)adv_ms,
           (unsigned int)filt,
           (unsigned int)mask,
           ack_ok ? 1 : 0);

  (void)http_request(&cfg_copy, "POST", "/api/v1/config-log", body, NULL, 0);
}

bool sync_client_query_analytics(char *out_buf, size_t out_sz)
{
  sync_config_t cfg_copy;
  EnterCriticalSection(&g_sync.lock);
  cfg_copy = g_sync.cfg;
  LeaveCriticalSection(&g_sync.lock);

  int status = http_request(&cfg_copy, "GET", "/api/v1/analytics", NULL, out_buf, out_sz);
  return (status >= 200 && status < 300);
}

void sync_client_get_stats(sync_stats_t *out)
{
  if (!out) return;
  EnterCriticalSection(&g_sync.lock);
  *out = g_sync.stats;
  LeaveCriticalSection(&g_sync.lock);
}

bool sync_client_query_health(char *out_buf, size_t out_sz)
{
  sync_config_t cfg;
  EnterCriticalSection(&g_sync.lock); cfg=g_sync.cfg; LeaveCriticalSection(&g_sync.lock);
  int status=http_request(&cfg,"GET","/api/v1/health",NULL,out_buf,out_sz);
  return status>=200 && status<300;
}
