/*
 * What the player did, kept with the settings of the system: the best score of each sheet, the last sheet opened in
 * each course, and the days played in a row.
 */
#include "slv.h"

#include <time.h>

/* The settings have short names: a letter and a hash (FNV-1a) of what is kept */
static void key_of(char letter, const char *a, const char *b, char out[12])
{
    uint32_t hash = 2166136261u;
    for (const char *c = a; *c; c++) hash = (hash ^ (uint8_t)*c) * 16777619u;
    hash = (hash ^ '/') * 16777619u;
    for (const char *c = b; *c; c++) hash = (hash ^ (uint8_t)*c) * 16777619u;
    snprintf(out, 12, "%c%08x", letter, (unsigned)hash);
}

int slv_best(const char *sheet)
{
    char key[12], text[12];
    key_of('s', slv_course, sheet, key);
    return eos_config_get(key, text, sizeof(text)) == ESP_OK ? atoi(text) : -1;
}

void slv_last_sheet(const char *sheet)
{
    char key[12];
    key_of('l', slv_course, "", key);
    eos_config_set(key, sheet);
}

bool slv_read_last_sheet(char *out, size_t size)
{
    char key[12];
    key_of('l', slv_course, "", key);
    return eos_config_get(key, out, size) == ESP_OK;
}

/* A number for the day of a moment, that follows the local calendar; 0 while the clock isn't set */
static int day_of(time_t when)
{
    struct tm local;
    localtime_r(&when, &local);
    return local.tm_year < 125 ? 0 : local.tm_year * 1000 + local.tm_yday;
}

static void read_streak(int *day, int *days)
{
    char text[24];
    *day = *days = 0;
    if (eos_config_get("slv_streak", text, sizeof(text)) != ESP_OK) return;
    *day = atoi(text);
    const char *space = strchr(text, ' ');
    if (space) *days = atoi(space + 1);
}

int slv_streak(void)
{
    int day, days;
    read_streak(&day, &days);
    const time_t now = time(NULL);
    /* Still running when the last day played is today or yesterday */
    return day && (day == day_of(now) || day == day_of(now - 86400)) ? days : 0;
}

bool slv_record(const char *sheet, int percent)
{
    const time_t now = time(NULL);
    const int today = day_of(now);
    int day, days;
    read_streak(&day, &days);
    if (today && day != today) {
        char text[24];
        snprintf(text, sizeof(text), "%d %d", today, day == day_of(now - 86400) ? days + 1 : 1);
        eos_config_set("slv_streak", text);
    }
    if (percent <= slv_best(sheet)) return false;
    char key[12], text[12];
    key_of('s', slv_course, sheet, key);
    snprintf(text, sizeof(text), "%d", percent);
    eos_config_set(key, text);
    return true;
}
