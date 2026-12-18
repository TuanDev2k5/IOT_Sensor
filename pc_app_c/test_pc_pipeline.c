/* Console integration harness: real C parser + disk queue + WinHTTP worker.
   Python test supplies a temporary queue and a loopback test server. */
#include "sync_client.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv)
{
  if (argc < 3) return 10;
  sync_config_t cfg;
  sync_load_config("__no_test_config__.ini",&cfg);
  snprintf(cfg.server_url,sizeof(cfg.server_url),"%s",argv[1]);
  snprintf(cfg.queue_file,sizeof(cfg.queue_file),"%s",argv[2]);
  snprintf(cfg.api_key,sizeof(cfg.api_key),"test-local-key");
  sync_client_start(&cfg,NULL,0);
  char line[512];
  while (fgets(line,sizeof(line),stdin)) {
    proto_msg_t msg;
    proto_parse_result_t kind=proto_parse_line(line,&msg);
    if (kind==PROTO_MSG_NODE) {
      if (!sync_client_enqueue_node(&msg.node)) { sync_client_stop(); return 11; }
    } else if (kind==PROTO_MSG_DATA) sync_client_enqueue_reading(&msg.data);
    else { sync_client_stop(); return 12; }
  }
  DWORD duration=argc>3?(DWORD)strtoul(argv[3],NULL,10):10000;
  ULONGLONG start=GetTickCount64();
  sync_stats_t stats;
  do {
    sync_client_get_stats(&stats);
    if (!stats.pending_count) break;
    Sleep(20);
  } while (GetTickCount64()-start < duration);
  sync_client_stop();
  printf("PC_PIPELINE pending=%lu synced=%lu http=%d\n",(unsigned long)stats.pending_count,(unsigned long)stats.synced_count,stats.last_http_status);
  return stats.pending_count ? 2 : 0;
}
