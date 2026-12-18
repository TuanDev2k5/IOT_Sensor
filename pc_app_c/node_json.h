#ifndef NODE_JSON_H
#define NODE_JSON_H
#include "protocol.h"
/* event_id and UTC timestamp are generated internally, never user strings. */
int node_json(char *out, size_t size, const proto_node_t *node, const char *event_id, const char *utc);
#endif
