/* A small JSON reader. The document is kept as read, and its texts are decoded in place. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct json json_t;
typedef int json_node_t;        /* 0: missing. Every function accepts it. */

/** Takes @a data (with a zero after the end), and frees it in json_free() or on failure. @return NULL when it isn't valid */
json_t *json_parse(char *data);
void json_free(json_t *json);

json_node_t json_root(const json_t *json);
json_node_t json_get(const json_t *json, json_node_t object, const char *key);
/** @return "" when it isn't a text */
const char *json_text(const json_t *json, json_node_t node);
/** Rounded. @a fallback when it isn't a number */
int json_int(const json_t *json, json_node_t node, int fallback);
bool json_bool(const json_t *json, json_node_t node, bool fallback);
int json_count(const json_t *json, json_node_t array);
json_node_t json_at(const json_t *json, json_node_t array, int index);
/** The first element, then the next one: 0 after the last */
json_node_t json_first(const json_t *json, json_node_t array);
json_node_t json_next(const json_t *json, json_node_t node);
