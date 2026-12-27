#include "json.h"

#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH 16

enum { OBJECT, ARRAY, TEXT, OTHER };

typedef struct {
    uint32_t type : 2;
    uint32_t text : 30;         /* position of the value: the text, or a number, true, false or null */
    uint32_t key;               /* position of the name in the object, 0 in an array */
    int32_t next, first;
} node_t;

struct json {
    char *data;
    char *p;
    node_t *nodes;
    int count, capacity;
};

static void skip_spaces(json_t *json)
{
    while (*json->p == ' ' || *json->p == '\n' || *json->p == '\r' || *json->p == '\t') json->p++;
}

static int hex4(const char *s)
{
    int value = 0;
    for (int i = 0; i < 4; i++) {
        const char c = s[i];
        const int digit = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
        if (digit < 0) return -1;
        value = value << 4 | digit;
    }
    return value;
}

static char *put_utf8(char *out, uint32_t c)
{
    if (c < 0x80) {
        *out++ = c;
    } else if (c < 0x800) {
        *out++ = 0xC0 | c >> 6;
        *out++ = 0x80 | (c & 0x3F);
    } else if (c < 0x10000) {
        *out++ = 0xE0 | c >> 12;
        *out++ = 0x80 | (c >> 6 & 0x3F);
        *out++ = 0x80 | (c & 0x3F);
    } else {
        *out++ = 0xF0 | c >> 18;
        *out++ = 0x80 | (c >> 12 & 0x3F);
        *out++ = 0x80 | (c >> 6 & 0x3F);
        *out++ = 0x80 | (c & 0x3F);
    }
    return out;
}

/* Decodes the text that starts at the current quote. @return its position, 0 on an error */
static uint32_t read_text(json_t *json)
{
    if (*json->p != '"') return 0;
    char *in = ++json->p, *out = in;
    const uint32_t start = in - json->data;
    while (*in != '"') {
        if (!*in) return 0;
        if (*in != '\\') {
            *out++ = *in++;
            continue;
        }
        const char escape = in[1];
        in += 2;
        switch (escape) {
            case 'n': *out++ = '\n'; break;
            case 't': *out++ = '\t'; break;
            case 'r': case 'b': case 'f': break;
            case '"': case '\\': case '/': *out++ = escape; break;
            case 'u': {
                int c = hex4(in);
                if (c < 0) return 0;
                in += 4;
                if (c >= 0xD800 && c < 0xDC00 && in[0] == '\\' && in[1] == 'u') {
                    const int low = hex4(in + 2);
                    if (low >= 0xDC00 && low < 0xE000) {
                        c = 0x10000 + ((c - 0xD800) << 10) + low - 0xDC00;
                        in += 6;
                    }
                }
                if (c) out = put_utf8(out, c);      /* never longer than its escape */
                break;
            }
            default: return 0;
        }
    }
    json->p = in + 1;
    *out = 0;
    return start;
}

static int add_node(json_t *json)
{
    if (json->count == json->capacity) {
        const int capacity = json->capacity ? json->capacity * 2 : 1280;     /* above 16 KB, the system uses the PSRAM */
        node_t *larger = realloc(json->nodes, capacity * sizeof(node_t));
        if (!larger) return 0;
        json->nodes = larger;
        json->capacity = capacity;
    }
    memset(&json->nodes[json->count], 0, sizeof(node_t));
    return json->count++;
}

/* @return the node, 0 on an error */
static int read_value(json_t *json, int depth)
{
    skip_spaces(json);
    const int node = add_node(json);
    if (!node || depth > MAX_DEPTH) return 0;
    const char start = *json->p;
    if (start == '"') {
        const uint32_t text = read_text(json);
        json->nodes[node].type = TEXT;
        json->nodes[node].text = text;
        return text ? node : 0;
    }
    if (start != '{' && start != '[') {
        json->nodes[node].type = OTHER;
        json->nodes[node].text = json->p - json->data;
        const char *begin = json->p;
        while (*json->p && !strchr(",]} \n\r\t", *json->p)) json->p++;
        return json->p > begin && strchr("-0123456789tfn", start) ? node : 0;
    }
    json->nodes[node].type = start == '{' ? OBJECT : ARRAY;
    const char end = start == '{' ? '}' : ']';
    json->p++;
    skip_spaces(json);
    if (*json->p == end) {
        json->p++;
        return node;
    }
    int previous = 0;
    while (true) {
        uint32_t key = 0;
        if (start == '{') {
            skip_spaces(json);
            key = read_text(json);
            skip_spaces(json);
            if (!key || *json->p != ':') return 0;
            json->p++;
        }
        const int child = read_value(json, depth + 1);
        if (!child) return 0;
        json->nodes[child].key = key;
        if (previous) json->nodes[previous].next = child;
        else json->nodes[node].first = child;
        previous = child;
        skip_spaces(json);
        const char c = *json->p;
        if (c != ',' && c != end) return 0;
        json->p++;
        if (c == end) return node;
    }
}

json_t *json_parse(char *data)
{
    json_t *json = calloc(1, sizeof(json_t));
    if (!json) {
        free(data);
        return NULL;
    }
    json->data = json->p = data;
    add_node(json);             /* number 0 means "missing" */
    if (json->count == 1 && read_value(json, 0)) {
        skip_spaces(json);
        if (!*json->p) return json;
    }
    json_free(json);
    return NULL;
}

void json_free(json_t *json)
{
    if (!json) return;
    free(json->data);
    free(json->nodes);
    free(json);
}

json_node_t json_root(const json_t *json) { return json ? 1 : 0; }

static bool is_list(const json_t *json, json_node_t node) { return json && node && json->nodes[node].type <= ARRAY; }

json_node_t json_first(const json_t *json, json_node_t array) { return is_list(json, array) ? json->nodes[array].first : 0; }

json_node_t json_next(const json_t *json, json_node_t node) { return json && node ? json->nodes[node].next : 0; }

json_node_t json_get(const json_t *json, json_node_t object, const char *key)
{
    json_node_t node = json_first(json, object);
    while (node && (!json->nodes[node].key || strcmp(json->data + json->nodes[node].key, key) != 0)) node = json->nodes[node].next;
    return node;
}

json_node_t json_at(const json_t *json, json_node_t array, int index)
{
    json_node_t node = json_first(json, array);
    while (node && index-- > 0) node = json->nodes[node].next;
    return node;
}

int json_count(const json_t *json, json_node_t array)
{
    int count = 0;
    for (json_node_t node = json_first(json, array); node; node = json->nodes[node].next) count++;
    return count;
}

const char *json_text(const json_t *json, json_node_t node)
{
    return json && node && json->nodes[node].type == TEXT ? json->data + json->nodes[node].text : "";
}

int json_int(const json_t *json, json_node_t node, int fallback)
{
    if (!json || !node || json->nodes[node].type != OTHER) return fallback;
    const char *s = json->data + json->nodes[node].text;
    if (*s != '-' && (*s < '0' || *s > '9')) return fallback;
    const double value = strtod(s, NULL);
    return (int)(value < 0 ? value - 0.5 : value + 0.5);
}

bool json_bool(const json_t *json, json_node_t node, bool fallback)
{
    if (!json || !node || json->nodes[node].type != OTHER) return fallback;
    const char c = json->data[json->nodes[node].text];
    return c == 't' ? true : c == 'f' ? false : fallback;
}
