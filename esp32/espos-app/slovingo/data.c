#include "data.h"

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "eos.h"
#include "esp_timer.h"

#define HOME "/data/slovingo"
#define DEFAULT_SITE "https://lstux.github.io/Slovingo/"
#define MAX_FILE (512 * 1024)
#define KEPT_FREE (512 * 1024)              /* room left to the other apps in the flash */
#define RETRY_US (30 * 1000000LL)           /* after a failure, the copies are used without trying the network */
#define CLOCK_SET 1700000000                /* before, the clock has not been set */

settings_t settings;

typedef struct { uint32_t sheet; int percent; } score_t;

static score_t *s_scores;
static int s_score_count, s_score_capacity;
static char s_cache[24];
static int64_t s_failed_at;

/* ---- Files ---- */

static char *read_file(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    char *data = NULL;
    fseek(file, 0, SEEK_END);
    const long length = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (length > 0 && length <= MAX_FILE) data = malloc(length + 1);
    if (data && fread(data, 1, length, file) != (size_t)length) {
        free(data);
        data = NULL;
    }
    fclose(file);
    if (data) {
        data[length] = 0;
        *size = length;
    }
    return data;
}

static void make_folders(char *path)
{
    for (char *slash = strchr(path + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = 0;
        mkdir(path, 0777);
        *slash = '/';
    }
}

/* Through another file: a power cut never leaves half of one. */
static bool write_file(char *path, const void *data, size_t size)
{
    static char part[40];
    uint64_t total, used;
    if (strncmp(path, "/data/", 6) == 0 && eos_fs_usage("/data", &total, &used) == ESP_OK && total - used < size + KEPT_FREE) return false;
    make_folders(path);
    snprintf(part, sizeof(part), "%s/download.part", strncmp(path, "/sd/", 4) == 0 ? "/sd/slovingo" : HOME);
    FILE *file = fopen(part, "wb");
    if (!file) return false;
    bool ok = fwrite(data, 1, size, file) == size;
    if (fclose(file) != 0) ok = false;
    if (ok) {
        unlink(path);
        ok = rename(part, path) == 0;
    }
    if (!ok) unlink(part);
    return ok;
}

/* ---- Settings ---- */

static void add_slash(char *text, size_t size)
{
    const size_t length = strlen(text);
    if (length && text[length - 1] != '/' && length + 1 < size) strcpy(text + length, "/");
}

static void settings_load(void)
{
    static char line[200];
    settings = (settings_t){ .site = DEFAULT_SITE, .name = "Líška", .questions = 10, .cache_hours = 12 };
    FILE *file = fopen(HOME "/settings.txt", "r");
    if (!file) return;
    while (fgets(line, sizeof(line), file)) {
        line[strcspn(line, "\r\n")] = 0;
        char *value = strchr(line, '=');
        if (!value) continue;
        *value++ = 0;
        if (strcmp(line, "site") == 0 && *value) strlcpy(settings.site, value, sizeof(settings.site));
        if (strcmp(line, "course") == 0) strlcpy(settings.course, value, sizeof(settings.course));
        if (strcmp(line, "name") == 0 && *value) strlcpy(settings.name, value, sizeof(settings.name));
        if (strcmp(line, "questions") == 0 && atoi(value) > 0) settings.questions = atoi(value);
        if (strcmp(line, "cache_hours") == 0 && atoi(value) >= 0) settings.cache_hours = atoi(value);
    }
    fclose(file);
    add_slash(settings.site, sizeof(settings.site));
    add_slash(settings.course, sizeof(settings.course));
}

void settings_save(void)
{
    FILE *file = fopen(HOME "/settings.txt", "w");
    if (!file) return;
    fprintf(file, "site=%s\ncourse=%s\nname=%s\nquestions=%d\ncache_hours=%d\n",
            settings.site, settings.course, settings.name, settings.questions, settings.cache_hours);
    fclose(file);
}

/* ---- Courses ---- */

/* The folder of the course among the copies: "sk-fr" for "sk-fr/api/" */
static const char *course_folder(void)
{
    static char folder[128];
    strlcpy(folder, settings.course, sizeof(folder));
    size_t length = strlen(folder);
    if (length > 5 && strcmp(folder + length - 5, "/api/") == 0) length -= 5;
    else if (length) length--;
    folder[length] = 0;
    for (char *c = folder; *c; c++) {
        if (!((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || *c == '-' || *c == '_')) *c = '_';
    }
    if (length > 40) memmove(folder, folder + length - 40, 41);     /* names are limited to 63 bytes in the flash */
    return folder;
}

static char *copy_path(const char *path)
{
    static char copy[256];
    if (*path == '/') snprintf(copy, sizeof(copy), "%s/%s%s", s_cache, course_folder(), path);
    else snprintf(copy, sizeof(copy), "%s/%s", s_cache, path);
    return copy;
}

static bool is_url(const char *text) { return strncmp(text, "http://", 7) == 0 || strncmp(text, "https://", 8) == 0; }

static const char *url_of(const char *path)
{
    static char url[384];
    if (*path == '/') snprintf(url, sizeof(url), "%s%s%s", is_url(settings.course) ? "" : settings.site, settings.course, path + 1);
    else snprintf(url, sizeof(url), "%s%s", settings.site, path);
    return url;
}

static bool is_recent(const char *copy)
{
    struct stat info;
    const time_t now = time(NULL);
    return now > CLOCK_SET && stat(copy, &info) == 0 && info.st_mtime > CLOCK_SET && now - info.st_mtime < settings.cache_hours * 3600;
}

static bool network_failed(void) { return s_failed_at && esp_timer_get_time() - s_failed_at < RETRY_US; }

bool data_is_kept(const char *path)
{
    struct stat info;
    const char *copy = copy_path(path);
    return is_recent(copy) || (network_failed() && stat(copy, &info) == 0);
}

data_result_t data_load(const char *path, bool refresh, eos_http_progress_t progress, char **data, size_t *size)
{
    char *copy = copy_path(path);
    if ((!refresh && is_recent(copy)) || network_failed()) {
        *data = read_file(copy, size);
        if (*data) return DATA_OK;
    }
    const eos_http_options_t options = { .timeout_ms = 10000, .max_size = MAX_FILE, .progress = progress };
    const esp_err_t error = eos_http_get(url_of(path), &options, (uint8_t **)data, size);
    if (error == ESP_OK) {
        s_failed_at = 0;
        write_file(copy, *data, *size);
        return DATA_OK;
    }
    if (error == ESP_ERR_NOT_FINISHED) return DATA_CANCELLED;
    if (error == ESP_FAIL || error == ESP_ERR_NOT_SUPPORTED) s_failed_at = esp_timer_get_time();
    *data = read_file(copy, size);
    if (*data) return DATA_OK;
    return error == ESP_ERR_NO_MEM ? DATA_NO_MEMORY : error == ESP_FAIL || error == ESP_ERR_NOT_SUPPORTED ? DATA_NO_NETWORK : DATA_MISSING;
}

/* Removes what is in the folder, except the files of the player. @a path has room for the names. */
static void remove_files(char *path, size_t size, int depth)
{
    const size_t length = strlen(path);
    DIR *folder = opendir(path);
    if (!folder) return;
    struct dirent *entry;
    while ((entry = readdir(folder)) != NULL) {
        if (entry->d_name[0] == '.' || strstr(entry->d_name, ".txt")) continue;
        snprintf(path + length, size - length, "/%s", entry->d_name);
        if (unlink(path) != 0 && depth < 4) {
            remove_files(path, size, depth + 1);
            rmdir(path);
        }
        path[length] = 0;
    }
    closedir(folder);
}

void data_clear(void)
{
    static char path[320];
    strlcpy(path, s_cache, sizeof(path));
    remove_files(path, sizeof(path), 0);
    s_failed_at = 0;
}

/* ---- Scores ---- */

/* The files are not read again when the course moves to another site: only the folder's name counts. */
static uint32_t score_key(const char *sheet)
{
    uint32_t hash = 2166136261u;
    for (const char *c = course_folder(); *c; c++) hash = (hash ^ (uint8_t)*c) * 16777619u;
    hash = (hash ^ '/') * 16777619u;
    for (const char *c = sheet; *c; c++) hash = (hash ^ (uint8_t)*c) * 16777619u;
    return hash;
}

/* @return true when it is better than before */
static bool score_set(uint32_t sheet, int percent)
{
    for (int i = 0; i < s_score_count; i++) {
        if (s_scores[i].sheet != sheet) continue;
        if (s_scores[i].percent >= percent) return false;
        s_scores[i].percent = percent;
        return true;
    }
    if (s_score_count == s_score_capacity) {
        score_t *larger = realloc(s_scores, (s_score_capacity + 64) * sizeof(score_t));
        if (!larger) return false;
        s_scores = larger;
        s_score_capacity += 64;
    }
    s_scores[s_score_count++] = (score_t){ sheet, percent };
    return true;
}

/* One line per record: "sheet percent". The best one counts. */
static void scores_load(void)
{
    char line[32];
    FILE *file = fopen(HOME "/scores.txt", "r");
    if (!file) return;
    while (fgets(line, sizeof(line), file)) {
        unsigned sheet;
        int percent;
        if (sscanf(line, "%x %d", &sheet, &percent) == 2) score_set(sheet, percent);
    }
    fclose(file);
}

int score_best(const char *sheet)
{
    const uint32_t key = score_key(sheet);
    for (int i = 0; i < s_score_count; i++) {
        if (s_scores[i].sheet == key) return s_scores[i].percent;
    }
    return -1;
}

bool score_record(const char *sheet, int percent)
{
    const uint32_t key = score_key(sheet);
    if (!score_set(key, percent)) return false;
    FILE *file = fopen(HOME "/scores.txt", "a");
    if (file) {
        fprintf(file, "%08x %d\n", (unsigned)key, percent);
        fclose(file);
    }
    return true;
}

/* ---- Days in a row ---- */

/* The number of the day, in local time. -1 when the clock has not been set */
static int today(void)
{
    const time_t now = time(NULL);
    if (now < CLOCK_SET) return -1;
    struct tm t;
    localtime_r(&now, &t);
    const int year = t.tm_year + 1900 - (t.tm_mon < 2), month = (t.tm_mon + 10) % 12;       /* from March */
    return year * 365 + year / 4 - year / 100 + year / 400 + (month * 306 + 5) / 10 + t.tm_mday;
}

int streak_record(void)
{
    const int day = today();
    if (day < 0) return 0;
    int last = -1, days = 0;
    char line[40];
    FILE *file = fopen(HOME "/days.txt", "r");
    if (file) {
        if (fgets(line, sizeof(line), file)) sscanf(line, "%d %d", &last, &days);
        fclose(file);
    }
    if (last == day && days > 0) return days;
    days = last == day - 1 && days > 0 ? days + 1 : 1;
    file = fopen(HOME "/days.txt", "w");
    if (file) {
        fprintf(file, "%d %d\n", day, days);
        fclose(file);
    }
    return days;
}

/* ---- */

void data_init(void)
{
    const eos_mount_t *mounts;
    const size_t count = eos_fs_mounts(&mounts);
    strcpy(s_cache, HOME);
    for (size_t i = 0; i < count; i++) {
        if (mounts[i].mounted && strcmp(mounts[i].path, "/sd") == 0) strcpy(s_cache, "/sd/slovingo");
    }
    mkdir(HOME, 0777);
    mkdir(s_cache, 0777);
    settings_load();
    scores_load();
}

void data_end(void)
{
    free(s_scores);
    s_scores = NULL;
    s_score_count = s_score_capacity = 0;
}
