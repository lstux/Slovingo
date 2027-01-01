/*
 * The course is the compact export of Slovingo (src/export_api.py): index.json, sheets/<id>.json,
 * exercises/<id>.json and img/. What was received is kept on the SD card, to go on without network.
 */
#include "slv.h"

#include <sys/stat.h>
#include "eos_http.h"
#include "eos_image.h"

char slv_course[SLV_URL];

void slv_choose_course(const char *url)
{
    snprintf(slv_course, sizeof(slv_course), "%s", url);
    eos_config_set("slv_course", url);
}

/* The file of the card that holds an address: a folder for each place it comes from */
static void kept_path(const char *base, const char *name, char *out, size_t size)
{
    uint32_t hash = 2166136261u;
    for (const char *c = base; *c; c++) hash = (hash ^ (uint8_t)*c) * 16777619u;
    mkdir("/sd/slovingo", 0755);
    snprintf(out, size, "/sd/slovingo/%08x", (unsigned)hash);
    mkdir(out, 0755);
    const size_t at = strlen(out);
    snprintf(out + at, size - at, "/%s", name);
    for (char *c = out + at + 1; *c; c++) {
        if (*c == '/') *c = '-';
    }
}

/* @return what was read, ending with a zero byte, or NULL */
static uint8_t *read_file(const char *path, size_t *size)
{
    struct stat info;
    if (stat(path, &info) != 0 || info.st_size <= 0 || info.st_size > 512 * 1024) return NULL;
    uint8_t *data = malloc(info.st_size + 1);
    FILE *file = data ? fopen(path, "rb") : NULL;
    if (file && fread(data, 1, info.st_size, file) == (size_t)info.st_size) {
        data[info.st_size] = 0;
        *size = info.st_size;
    } else {
        free(data);
        data = NULL;
    }
    if (file) fclose(file);
    return data;
}

/* @param again receive it even when the card has it */
static uint8_t *fetch(const char *base, const char *name, bool again, size_t *size)
{
    char url[SLV_URL + 160], path[256];
    snprintf(url, sizeof(url), "%s%s", base, name);
    kept_path(base, name, path, sizeof(path));
    uint8_t *data = NULL;
    if (!again && (data = read_file(path, size)) != NULL) return data;
    const eos_http_options_t options = { .timeout_ms = 8000, .max_size = 512 * 1024 };
    const esp_err_t err = eos_http_download(url, path, &options, NULL);
    /* Without a card the file can't be written: kept in memory only */
    if (err == ESP_ERR_INVALID_STATE && eos_http_get(url, &options, &data, size) == ESP_OK) return data;
    return read_file(path, size);               /* the new one, or the one that was there */
}

cJSON *slv_json(const char *base, const char *name)
{
    size_t size;
    uint8_t *data = fetch(base, name, true, &size);
    if (!data) return NULL;
    cJSON *json = cJSON_Parse((const char *)data);
    free(data);
    return json;
}

uint16_t *slv_picture(const char *name, int *width, int *height)
{
    size_t size;
    uint8_t *data = fetch(slv_course, name, false, &size);
    if (!data) return NULL;
    eos_color_t *pixels = NULL;
    if (eos_jpeg_decode(data, size, 1024, 600, &pixels, width, height) != ESP_OK) pixels = NULL;
    free(data);
    return pixels;
}

const char *slv_str(const cJSON *object, const char *name)
{
    const char *value = cJSON_GetStringValue(cJSON_GetObjectItem(object, name));
    return value ? value : "";
}

/* What lv_font_conv was given for the fonts of the app */
static bool drawn(uint32_t c)
{
    return c == '\n' || (c >= 0x20 && c <= 0x7E) || (c >= 0xA0 && c <= 0x17F) || c == 0x2013 || c == 0x2014
        || (c >= 0x2018 && c <= 0x201E) || c == 0x2022 || c == 0x2026 || c == 0x2192;
}

void slv_clean(const char *from, char *out, size_t size)
{
    static char player[32];
    if (!player[0] && eos_config_get("slv_name", player, sizeof(player)) != ESP_OK) snprintf(player, sizeof(player), "Líška");
    size_t at = 0;
    while (*from && at + 5 < size) {
        if (strncmp(from, "[USER_NAME]", 11) == 0) {
            at += snprintf(out + at, size - at, "%s", player);
            if (at >= size) at = size - 1;
            from += 11;
            continue;
        }
        const uint8_t first = (uint8_t)*from;
        const int length = first < 0x80 ? 1 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
        uint32_t c = length == 1 ? first : first & (0x7F >> length);
        int i = 1;
        for (; i < length && from[i]; i++) c = c << 6 | ((uint8_t)from[i] & 0x3F);
        if (c == 0xA0 || c == 0x202F) {             /* the narrow space of French punctuation */
            out[at++] = ' ';
        } else if (drawn(c)) {
            memcpy(out + at, from, i);
            at += i;
        }
        from += i;
    }
    while (at && out[at - 1] == ' ') at--;
    out[at] = 0;
}
