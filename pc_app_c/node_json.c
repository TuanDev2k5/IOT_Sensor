#include "node_json.h"
#include <stdio.h>

int node_json(char *out, size_t size, const proto_node_t *n, const char *event_id, const char *utc)
{
  if (!n || n->id < 1 || n->id > 3 || n->sensor_type != n->id) return -1;
  char value[40], aux[40], digital[8];
  if (!n->ok) snprintf(value, sizeof(value), "null");
  else if (n->sensor_type == 2) snprintf(value, sizeof(value), "%.2f", n->value / 100.0);
  else snprintf(value, sizeof(value), "%ld", (long)n->value);
  if (!n->ok || n->sensor_type == 1) snprintf(aux, sizeof(aux), "null");
  else if (n->sensor_type == 2) snprintf(aux, sizeof(aux), "%.2f", (int16_t)n->aux / 100.0);
  else snprintf(aux, sizeof(aux), "%u", n->aux);
  if (n->sensor_type == 3) snprintf(digital, sizeof(digital), "%u", n->digital);
  else snprintf(digital, sizeof(digital), "null");
  const char *type = n->sensor_type == 1 ? "lux" : n->sensor_type == 2 ? "temperature" : "soil";
  return snprintf(out, size,
    "{\"node_id\":%u,\"device_name\":\"I26_0%u\",\"sensor_type\":\"%s\","
    "\"client_event_id\":\"%s\",\"recorded_at\":\"%s\",\"seq\":%lu,"
    "\"sensor_ok\":%s,\"value\":%s,\"aux\":%s,\"soil_do\":%s,\"error_code\":%u,"
    "\"sample_period_ms\":%u,\"adv_period_ms\":%u}",
    n->id,n->id,type,event_id,utc,(unsigned long)n->seq,n->ok?"true":"false",value,aux,digital,n->err,n->period_ms,n->adv_ms);
}
