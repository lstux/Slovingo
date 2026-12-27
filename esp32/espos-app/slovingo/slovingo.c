/*
 * Slovingo: the courses of https://github.com/lstux/Slovingo, as an app for EspOS.
 *
 * One file for every ESP32-S3 board: the size of the screen is read at the start, and everything else (touch,
 * keys, network, files) comes from the system.
 */
#include "screens.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eos_app.h"
#include "eos_gfx.h"
#include "eos_image.h"
#include "eos_input.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MAX_ACTIONS 72
#define MAX_COURSES 16
#define DRAG 10                 /* pixels before a touch is no longer a tap */
#define SWIPE 50
#define LOADING_AFTER_US 250000

enum { DO_COURSES = ACTION_SCREEN, DO_COURSE, DO_CLEAR, DO_REFRESH, DO_GROUP, DO_SHEET, DO_READ, DO_EXERCISES, DO_RETRY };

int g_width, g_height;
json_t *g_index;
sheet_t *g_sheets;
int g_sheet_count, g_sheet = -1;
group_t *g_groups;
int g_group_count, g_group = -1;

static screen_t s_screen;
static bool s_running, s_dirty, s_new, s_has_map;
static int s_focus = -1;        /* the zone chosen with the keys */
static struct { uint8_t action; int16_t argument; } s_actions[MAX_ACTIONS];
static int64_t s_tick_at;
static int s_first_fixed;
static const char *s_error;
static json_t *s_courses;
static bool s_cleared;

/* The words of the themes come from the course's index. The first one is for the others. */
static const struct { const char *key; const image_t *icon; uint32_t color; } THEMES[] = {
    { "default", &theme_default, COLOR_BUTTON },   { "basics", &theme_basics, 0x6F5200 },
    { "family", &theme_family, 0x551C31 },         { "house", &theme_house, 0x253948 },
    { "food", &theme_food, 0x732C12 },             { "time", &theme_time, 0x072E43 },
    { "shopping", &theme_shopping, 0x691942 },     { "city", &theme_city, 0x06367E },
    { "weather", &theme_weather, 0x253973 },       { "mountains", &theme_mountains, 0x16402A },
    { "easter", &theme_easter, 0x402A64 },         { "animals", &theme_animals, 0x643E09 },
    { "games", &theme_games, 0x2F4900 },           { "sea", &theme_sea, 0x064946 },
};

/* ---- Tools ---- */

int random_below(int limit) { return limit > 0 ? (int)(esp_random() % (uint32_t)limit) : 0; }

void shuffle(int *values, int count)
{
    for (int i = count - 1; i > 0; i--) {
        const int j = random_below(i + 1), value = values[i];
        values[i] = values[j];
        values[j] = value;
    }
}

const char *clean(const char *text)
{
    static char buffers[8][1200];
    static int turn;
    char *out = buffers[turn = (turn + 1) % 8];
    char *p = out, *end = out + sizeof(buffers[0]) - 5;
    while (*text && p < end) {
        if (strncmp(text, "[USER_NAME]", 11) == 0) {
            p += snprintf(p, end - p, "%s", settings.name);
            if (p > end) p = end;
            text += 11;
            continue;
        }
        if (strncmp(text, "[ASK_USER_NAME]", 15) == 0) {        /* a form of the web page. Here, the name is in the settings */
            text += 15;
            continue;
        }
        const char *start = text;
        const uint32_t c = ui_next_char(&text);
        const bool space = c == ' ' || c == '\t' || c == 0x2009;
        if (space || c == 0x2011) {
            if (space && (p == out || p[-1] == ' ' || p[-1] == '\n')) continue;     /* around an emoji */
            if (space && p > out + 1 && (uint8_t)p[-2] == 0xC2 && (uint8_t)p[-1] == 0xAB) *p++ = 0xC2, *p++ = 0xA0;    /* after « */
            else *p++ = space ? ' ' : '-';
        } else if (c == 0x202F) {                                                   /* narrow no-break space */
            *p++ = 0xC2;
            *p++ = 0xA0;
        } else if ((c == '?' || c == '!' || c == ':' || c == ';' || c == 0xBB) && p > out + 1 && p[-1] == ' ') {
            p[-1] = 0xC2;                                                           /* these signs stay on the line of the word */
            *p++ = 0xA0;
            while (start < text) *p++ = *start++;
        } else if (c == '\n' || c == 1 || c == 2 || ui_has_char(c)) {
            while (start < text) *p++ = *start++;
        }
    }
    while (p > out && p[-1] == ' ') p--;
    *p = 0;
    return out;
}

const char *title_end(const char *title)
{
    const char *dash = strstr(title, "—");
    if (dash) {
        dash += strlen("—");
    } else {
        dash = strstr(title, " - ");
        if (dash) dash += 2;
    }
    while (dash && *dash == ' ') dash++;
    return dash && *dash ? dash : title;
}

/* ---- Pieces of the screens ---- */

static uint32_t lighter(uint32_t color)
{
    uint32_t result = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const uint32_t part = color >> shift & 0xFF;
        result |= (part + (255 - part) * 18 / 100) << shift;
    }
    return result;
}

void zone(int x, int y, int width, int height, int action, int argument)
{
    const int number = ui_zone(x, y, width, height);
    if (number < 0) return;
    s_actions[number].action = action;
    s_actions[number].argument = argument;
}

#define BUTTON_PADDING 8

int button_height(int width, const char *text, const image_t *icon)
{
    const int left = icon ? icon->width + 2 * BUTTON_PADDING : BUTTON_PADDING;
    const int height = ui_text_height(text, &font_small, width - left - BUTTON_PADDING) + 14;
    return icon && height < icon->height + 6 ? icon->height + 6 : height;
}

int button(int x, int y, int width, const char *text, uint32_t color, const image_t *icon, int action, int argument)
{
    const int height = button_height(width, text, icon);
    const int left = icon ? icon->width + 2 * BUTTON_PADDING : BUTTON_PADDING;
    const int text_width = width - left - BUTTON_PADDING;
    ui_box(x, y, width, height, 8, lighter(color), color);
    if (icon) ui_image(x + BUTTON_PADDING, y + (height - icon->height) / 2, icon);
    ui_text(x + left, y + (height - ui_text_height(text, &font_small, text_width)) / 2, text_width, text, &font_small,
            icon ? UI_LEFT : UI_CENTER, UI_WHITE, COLOR_GOLD);
    zone(x, y, width, height, action, argument);
    return height;
}

int centered(int y, const char *text, const font_t *font, uint32_t color)
{
    return ui_text(MARGIN, y, g_width - 2 * MARGIN, text, font, UI_CENTER, color, COLOR_DIM);
}

int progress_bar(int x, int y, int width, int percent)
{
    ui_box(x, y, width, 8, 4, COLOR_CARD, COLOR_CARD);
    if (percent > 0) ui_box(x, y, 8 + (width - 8) * percent / 100, 8, 4, lighter(COLOR_TITLE), COLOR_TITLE);
    return 8;
}

int heading(int y, const image_t *image, const char *text, const font_t *font)
{
    const int left = MARGIN + image->width + 8, width = g_width - left - MARGIN;
    const int text_height = ui_text_height(text, font, width);
    const int height = text_height > image->height ? text_height : image->height;
    ui_image(MARGIN, y + (height - image->height) / 2, image);
    ui_text(left, y + (height - text_height) / 2, width, text, font, UI_LEFT, UI_WHITE, COLOR_DIM);
    return height;
}

void footer(int content_height, const char *text, bool previous, bool next)
{
    const int y = g_height - FOOTER, size = 44;
    ui_content_height(content_height);
    s_first_fixed = ui_zone_count();
    ui_fixed();
    ui_box(0, y, g_width, FOOTER, 0, 0x1A2028, 0x1A2028);
    const struct { bool shown; int x; const char *sign; int action; } BUTTONS[] = {
        { true, MARGIN, s_screen == SCREEN_MAP || (s_screen == SCREEN_GROUPS && !s_has_map) || (s_screen == SCREEN_COURSES && !g_index) ? "⌂" : "←", ACTION_BACK },
        { previous, g_width - MARGIN - 2 * size - 4, "◀", ACTION_PREVIOUS },
        { next, g_width - MARGIN - size, "▶", ACTION_NEXT },
    };
    for (int i = 0; i < 3; i++) {
        if (!BUTTONS[i].shown) continue;
        ui_box(BUTTONS[i].x, y + 3, size, FOOTER - 6, 8, lighter(COLOR_BUTTON), COLOR_BUTTON);
        ui_text(BUTTONS[i].x, y + (FOOTER - font_large.line_height) / 2, size, BUTTONS[i].sign, &font_large, UI_CENTER, UI_WHITE, UI_WHITE);
        zone(BUTTONS[i].x - 2, y, size + 4, FOOTER, BUTTONS[i].action, 0);
    }
    if (text) {
        ui_text(MARGIN + size + 4, y + (FOOTER - font_small.line_height) / 2, g_width - 2 * MARGIN - 3 * size - 12, text, &font_small,
                UI_CENTER, UI_WHITE, COLOR_DIM);
    }
}

/* ---- Loading ---- */

static int64_t s_loading_since;
static bool s_loading_shown, s_loading_touch;

/* The fox jumps while a file arrives. */
static bool on_progress(size_t received, size_t total, void *ctx)
{
    const int64_t now = esp_timer_get_time();
    int x, y;
    const bool touch = eos_touch_read(&x, &y);
    eos_key_t key;
    while (eos_key_read(&key, 0)) {
        if ((key == EOS_KEY_BACK || key == EOS_KEY_ESC) && !touch && !s_loading_touch) return false;
    }
    if (now - s_loading_since < LOADING_AFTER_US) return true;
    if (touch && !s_loading_touch && s_loading_shown && y >= g_height - FOOTER && x < 60) return false;
    s_loading_touch = touch;

    const int phase = (int)((now / 1000) % 700) - 350;          /* one jump in 0.7 s */
    const int jump = 28 - phase * phase * 28 / (350 * 350);
    const int middle = (g_height - FOOTER) / 2;
    ui_clear(g_height - FOOTER);
    ui_image((g_width - fox_happy_64.width) / 2, middle - 54 - jump, &fox_happy_64);
    centered(middle + 20, "Chargement…", &font_large, UI_WHITE);
    if (total) progress_bar(g_width / 4, middle + 54, g_width / 2, (int)(received * 100 / total));
    footer(0, NULL, false, false);
    if (s_loading_shown) ui_paint_rows(middle - 84, middle + 64);
    else ui_paint();
    s_loading_shown = true;
    return true;
}

static void loading_start(void)
{
    s_loading_since = esp_timer_get_time();
    s_loading_shown = false;
    s_loading_touch = true;     /* the finger that opened it may still be there */
}

bool load_file(const char *path, bool again, bool quiet, char **data, size_t *size)
{
    static const char *const REASONS[] = {
        [DATA_NO_NETWORK] = "Pas de réseau. Vérifie le WiFi dans les réglages, puis réessaie.",
        [DATA_MISSING] = "Le site ne donne pas ce fichier.",
        [DATA_NO_MEMORY] = "Pas assez de mémoire.",
    };
    if (!s_loading_since) loading_start();
    const data_result_t result = data_load(path, again, on_progress, data, size);
    if (result == DATA_OK) return true;
    if (quiet) return false;
    s_dirty = true;             /* the loading screen may be there */
    if (result != DATA_CANCELLED) {
        s_error = REASONS[result];
        show(SCREEN_ERROR);
    }
    return false;
}

json_t *load_json(const char *path, bool again, bool quiet)
{
    char *data;
    size_t size;
    if (!load_file(path, again, quiet, &data, &size)) return NULL;
    json_t *json = json_parse(data);
    if (!json && !quiet) {
        s_error = "Ce fichier du cours est illisible.";
        show(SCREEN_ERROR);
    }
    return json;
}

bool load_image(const char *path, int max_width, int max_height, image_t *image)
{
    char *data;
    size_t size;
    eos_color_t *pixels;
    if (!load_file(path, false, true, &data, &size)) return false;
    const esp_err_t error = eos_jpeg_decode((const uint8_t *)data, size, max_width, max_height, &pixels, &image->width, &image->height);
    free(data);
    if (error != ESP_OK) return false;
    image->colors = pixels;
    image->alpha = NULL;
    return true;
}

void image_free(image_t *image)
{
    free((void *)image->colors);
    memset(image, 0, sizeof(*image));
}

/* ---- The course ---- */

static void course_free(void)
{
    quiz_free();
    reader_free();
    map_free();
    s_has_map = false;
    json_free(g_index);
    free(g_sheets);
    free(g_groups);
    g_index = NULL;
    g_sheets = NULL;
    g_groups = NULL;
    g_sheet_count = g_group_count = 0;
    g_sheet = g_group = -1;
}

static int theme_of(const char *key)
{
    for (size_t i = 1; i < sizeof(THEMES) / sizeof(THEMES[0]); i++) {
        if (strcmp(THEMES[i].key, key) == 0) return i;
    }
    return 0;
}

/* The series, in the order of the course */
static bool sort_sheets(void)
{
    const json_node_t list = json_get(g_index, json_root(g_index), "sheets");
    const int count = json_count(g_index, list);
    g_sheets = calloc(count + 1, sizeof(sheet_t));
    g_groups = calloc(count + 1, sizeof(group_t));
    if (!count || !g_sheets || !g_groups) return false;
    for (json_node_t node = json_first(g_index, list); node; node = json_next(g_index, node)) {
        const char *category = json_text(g_index, json_get(g_index, node, "cat"));
        const char *series = json_text(g_index, json_get(g_index, node, "sub"));
        int group = 0;
        while (group < g_group_count && (strcmp(g_groups[group].category, category) != 0 || strcmp(g_groups[group].series, series) != 0)) group++;
        group_t *g = &g_groups[group];
        if (group == g_group_count) {
            g_group_count++;
            g->category = category;
            g->series = series;
            const char *label = json_text(g_index, json_get(g_index, node, "sub_label"));
            strlcpy(g->label, clean(*label ? label : category), sizeof(g->label));
            if (g->label[0] >= 'a' && g->label[0] <= 'z') g->label[0] -= 'a' - 'A';
            g->theme = theme_of(json_text(g_index, json_get(g_index, node, "theme")));
        }
        sheet_t *sheet = &g_sheets[g_sheet_count++];
        sheet->node = node;
        sheet->id = json_text(g_index, json_get(g_index, node, "id"));
        sheet->group = group;
        sheet->best = score_best(sheet->id);
        static const char *const TYPES[] = { "qcm", "fill-blank", "order", "match" };
        const json_node_t exercises = json_get(g_index, node, "ex");
        for (int i = 0; i < 4; i++) sheet->exercises += json_int(g_index, json_get(g_index, exercises, TYPES[i]), 0);
        g->count++;
    }
    return true;
}

static void open_courses(bool again)
{
    if (again || !s_courses) {
        json_t *courses = load_json("courses.json", again, true);
        if (courses) {
            json_free(s_courses);
            s_courses = courses;
        }
    }
    show(SCREEN_COURSES);
}

static void open_home(void) { show(s_has_map ? SCREEN_MAP : SCREEN_GROUPS); }

static void open_course(bool again)
{
    course_free();
    g_index = load_json("/index.json", again, false);
    if (!g_index) {
        if (s_screen != SCREEN_ERROR) open_courses(false);      /* given up */
        return;
    }
    if (!sort_sheets()) {
        course_free();
        s_error = "Ce cours est vide.";
        show(SCREEN_ERROR);
        return;
    }
    s_has_map = json_bool(g_index, json_get(g_index, json_root(g_index), "map"), false) && map_load(again);
    open_home();
}

static void open_sheet(int sheet)
{
    if (sheet < 0 || sheet >= g_sheet_count) return;
    g_sheet = sheet;
    g_group = g_sheets[sheet].group;
    show(SCREEN_SHEET);
}

/* ---- The simple screens ---- */

static void courses_build(void)
{
    int y = MARGIN;
    y += centered(y, "Choisis ton cours", &font_large, COLOR_TITLE) + GAP;
    const json_node_t list = json_get(s_courses, json_root(s_courses), "courses");
    int i = 0;
    for (json_node_t node = json_first(s_courses, list); node && i < MAX_COURSES; node = json_next(s_courses, node), i++) {
        const char *title = clean(json_text(s_courses, json_get(s_courses, node, "title")));
        y += button(MARGIN, y, g_width - 2 * MARGIN, title, COLOR_READ, &theme_mountains, DO_COURSE, i) + GAP;
    }
    if (!i) {
        y += centered(y, "Liste des cours indisponible (pas de réseau ?)", &font_small, COLOR_DIM) + GAP;
        y += button(MARGIN, y, g_width - 2 * MARGIN, "Réessayer", COLOR_READ, NULL, DO_REFRESH, 0) + GAP;
    }
    y += button(MARGIN, y, g_width - 2 * MARGIN, s_cleared ? "Cache vidé" : "Vider le cache", COLOR_WARNING, NULL, DO_CLEAR, 0) + GAP;
    footer(y, NULL, false, false);
}

static void groups_build(void)
{
    static char text[96];
    int y = MARGIN;
    const json_node_t greeting = json_get(g_index, json_root(g_index), "greeting");
    const char *hello = clean(json_text(g_index, json_get(g_index, greeting, "t")));
    if (*hello) {
        snprintf(text, sizeof(text), "%s\n\1%s\2", hello, clean(json_text(g_index, json_get(g_index, greeting, "n"))));
        y += heading(y, &fox_neutral_40, text, &font_small) + GAP;
    }
    y += centered(y, clean(json_text(g_index, json_get(g_index, json_root(g_index), "title"))), &font_large, COLOR_TITLE) + GAP;
    for (int i = 0; i < g_group_count; i++) g_groups[i].done = 0;
    for (int i = 0; i < g_sheet_count; i++) g_groups[g_sheets[i].group].done += g_sheets[i].best >= DONE_PERCENT;
    for (int i = 0; i < g_group_count; i++) {
        const group_t *g = &g_groups[i];
        if (g->done) snprintf(text, sizeof(text), "%s  \1%d/%d\2", g->label, g->done, g->count);
        else snprintf(text, sizeof(text), "%s (%d)", g->label, g->count);
        y += button(MARGIN, y, g_width - 2 * MARGIN, text, THEMES[g->theme].color, THEMES[g->theme].icon, DO_GROUP, i) + GAP;
    }
    const int half = (g_width - 2 * MARGIN - GAP) / 2;
    button(MARGIN, y, half, "Changer de cours", COLOR_BUTTON, NULL, DO_COURSES, 0);
    y += button(MARGIN + half + GAP, y, half, "Actualiser", COLOR_BUTTON, NULL, DO_REFRESH, 0) + GAP;
    footer(y, NULL, false, false);
}

static void sheets_build(void)
{
    static char text[200];
    int y = MARGIN;
    const group_t *g = &g_groups[g_group];
    y += heading(y, THEMES[g->theme].icon, g->label, &font_large) + GAP;
    for (int i = 0; i < g_sheet_count; i++) {
        if (g_sheets[i].group != g_group) continue;
        const char *title = clean(title_end(json_text(g_index, json_get(g_index, g_sheets[i].node, "title"))));
        if (g_sheets[i].best >= 0) snprintf(text, sizeof(text), "%s  \1%d %%\2", title, g_sheets[i].best);
        else strlcpy(text, title, sizeof(text));
        y += button(MARGIN, y, g_width - 2 * MARGIN, text, THEMES[g->theme].color, NULL, DO_SHEET, i) + GAP;
    }
    footer(y, NULL, g_group > 0, g_group + 1 < g_group_count);
}

static void sheet_build(void)
{
    static char text[64];
    int y = MARGIN;
    const sheet_t *sheet = &g_sheets[g_sheet];
    y += heading(y, &fox_neutral_40, clean(title_end(json_text(g_index, json_get(g_index, sheet->node, "title")))), &font_small) + GAP;
    if (sheet->best >= 0) {
        snprintf(text, sizeof(text), "Meilleur score : %d %%", sheet->best);
        y += centered(y, text, &font_small, sheet->best >= 100 ? 0x81C784 : sheet->best >= 70 ? COLOR_GOLD : UI_WHITE) + GAP;
    }
    y += button(MARGIN, y, g_width - 2 * MARGIN, "Lire la fiche", COLOR_READ, NULL, DO_READ, 0) + GAP;
    if (sheet->exercises) {
        snprintf(text, sizeof(text), "Exercices (%d)", sheet->exercises);
        y += button(MARGIN, y, g_width - 2 * MARGIN, text, COLOR_EXERCISES, NULL, DO_EXERCISES, 0) + GAP;
    } else {
        y += centered(y, "Pas d'exercice pour cette fiche", &font_small, COLOR_DIM) + GAP;
    }
    snprintf(text, sizeof(text), "%d/%d", g_sheet + 1, g_sheet_count);
    footer(y, text, g_sheet > 0, g_sheet + 1 < g_sheet_count);
}

static void error_build(void)
{
    int y = 2 * MARGIN;
    ui_image((g_width - fox_sad_64.width) / 2, y, &fox_sad_64);
    y += fox_sad_64.height + GAP;
    y += centered(y, s_error, &font_small, UI_WHITE) + 2 * GAP;
    y += button(MARGIN, y, g_width - 2 * MARGIN, "Réessayer", COLOR_READ, NULL, DO_RETRY, 0) + GAP;
    footer(y, NULL, false, false);
}

/* ---- From one screen to the other ---- */

void refresh(void) { s_dirty = true; }

void show(screen_t screen)
{
    s_screen = screen;
    s_focus = s_focus >= 0 ? 0 : -1;
    s_tick_at = 0;
    ui_scroll_to(0);
    s_dirty = s_new = true;
}

void call_later(int ms) { s_tick_at = ms ? esp_timer_get_time() + ms * 1000LL : 0; }

static void build(void)
{
    static void (*const BUILD[])(void) = {
        [SCREEN_COURSES] = courses_build, [SCREEN_MAP] = map_build, [SCREEN_GROUPS] = groups_build,
        [SCREEN_SHEETS] = sheets_build, [SCREEN_SHEET] = sheet_build, [SCREEN_READER] = reader_build,
        [SCREEN_QUIZ] = quiz_build, [SCREEN_RESULT] = result_build, [SCREEN_ERROR] = error_build,
    };
    s_dirty = false;
    ui_clear(g_height - FOOTER);
    BUILD[s_screen]();
    if (s_focus >= ui_zone_count()) s_focus = ui_zone_count() - 1;
    ui_focus(s_focus);
    if (s_new && ui_scroll_to(0)) ui_focus(s_focus = -1);       /* the top first */
    s_new = false;
    ui_paint();
}

static void go_back(void)
{
    switch (s_screen) {
        case SCREEN_COURSES:
            if (g_index) open_home();
            else s_running = false;
            break;
        case SCREEN_MAP: s_running = false; break;
        case SCREEN_GROUPS:
            if (s_has_map) show(SCREEN_MAP);
            else s_running = false;
            break;
        case SCREEN_SHEETS: open_home(); break;
        case SCREEN_SHEET: show(SCREEN_SHEETS); break;
        case SCREEN_READER:
            reader_free();
            show(SCREEN_SHEET);
            break;
        case SCREEN_QUIZ:
        case SCREEN_RESULT:
            quiz_free();
            show(SCREEN_SHEET);
            break;
        case SCREEN_ERROR:
            if (g_index) show(g_sheet >= 0 ? SCREEN_SHEET : SCREEN_GROUPS);
            else open_courses(false);
            break;
    }
}

static void choose_course(int number)
{
    const json_node_t list = json_get(s_courses, json_root(s_courses), "courses");
    const char *index = json_text(s_courses, json_get(s_courses, json_at(s_courses, list, number), "api"));
    const char *name = strstr(index, "index.json");
    if (!name || name - index >= (int)sizeof(settings.course)) return;
    memcpy(settings.course, index, name - index);
    settings.course[name - index] = 0;
    settings_save();
    open_course(false);
}

static void simple_action(int action, int argument)
{
    switch (action) {
        case ACTION_PREVIOUS:
        case ACTION_NEXT: {
            const int step = action == ACTION_NEXT ? 1 : -1;
            if (s_screen == SCREEN_SHEET) {
                open_sheet(g_sheet + step);
            } else if (s_screen == SCREEN_SHEETS && g_group + step >= 0 && g_group + step < g_group_count) {
                g_group += step;
                show(SCREEN_SHEETS);
            }
            break;
        }
        case DO_COURSES: open_courses(false); break;
        case DO_COURSE: choose_course(argument); break;
        case DO_CLEAR:
            data_clear();
            s_cleared = true;
            refresh();
            break;
        case DO_REFRESH:
            if (s_screen == SCREEN_COURSES) open_courses(true);
            else open_course(true);
            break;
        case DO_GROUP:
            g_group = argument;
            show(SCREEN_SHEETS);
            break;
        case DO_SHEET: open_sheet(argument); break;
        case DO_READ:
            if (reader_open()) show(SCREEN_READER);
            break;
        case DO_EXERCISES:
            if (quiz_start()) show(SCREEN_QUIZ);
            break;
        case DO_RETRY:
            if (!g_index) open_course(false);
            else go_back();
            break;
    }
}

static void act(int action, int argument)
{
    s_loading_since = 0;
    if (action != DO_CLEAR) s_cleared = false;
    if (action == ACTION_BACK) {
        go_back();
        return;
    }
    switch (s_screen) {
        case SCREEN_MAP: map_action(action, argument); break;
        case SCREEN_READER: reader_action(action, argument); break;
        case SCREEN_QUIZ: quiz_action(action, argument); break;
        case SCREEN_RESULT: result_action(action, argument); break;
        default: simple_action(action, argument); break;
    }
}

/* ---- Touch and keys ---- */

static int s_start_x, s_start_y, s_last_x, s_last_y, s_start_scroll;
static bool s_down, s_moved, s_sideways;
static float s_speed;           /* of the scrolling, in pixels per 10 ms */
static int64_t s_moved_at, s_touched_at;

static void read_touch(void)
{
    int x, y;
    const int64_t now = esp_timer_get_time();
    if (eos_touch_read(&x, &y)) {
        s_touched_at = now;
        if (!s_down) {
            s_down = true;
            s_moved = s_speed > 1 || s_speed < -1;              /* a touch that only stops the scrolling */
            s_sideways = false;
            s_speed = 0;
            s_start_x = s_last_x = x;
            s_start_y = s_last_y = y;
            s_start_scroll = ui_scroll();
            s_moved_at = now;
            if (s_focus >= 0) {
                s_focus = -1;
                ui_focus(-1);
            }
            if (!s_moved) ui_press(ui_zone_at(x, y));
            ui_paint();
            return;
        }
        const int dx = x - s_start_x, dy = y - s_start_y;
        if (!s_moved && (abs(dx) > DRAG || abs(dy) > DRAG)) {
            s_moved = true;
            s_sideways = abs(dx) > abs(dy);
            ui_press(-1);
            ui_paint();
        }
        if (s_moved && !s_sideways && y != s_last_y) {
            const int time = (int)((now - s_moved_at) / 1000);
            s_speed = (s_last_y - y) * 10.0f / (time > 0 ? time : 1);
            s_last_y = y;
            s_moved_at = now;
            if (s_start_y < g_height - FOOTER && ui_scroll_to(s_start_scroll - dy)) ui_paint();
        }
        s_last_x = x;
        s_last_y = y;
        return;
    }
    if (s_down) {
        s_down = false;
        ui_press(-1);
        if (now - s_moved_at > 80000) s_speed = 0;              /* the finger had stopped */
        if (!s_moved) {
            const int target = ui_zone_at(s_start_x, s_start_y);
            refresh();
            if (target >= 0) act(s_actions[target].action, s_actions[target].argument);
        } else if (s_sideways && abs(s_last_x - s_start_x) > SWIPE) {
            act(s_last_x < s_start_x ? ACTION_NEXT : ACTION_PREVIOUS, 0);
        }
        s_touched_at = esp_timer_get_time();
        return;
    }
    if (s_speed > 1 || s_speed < -1) {
        s_speed *= 0.93f;
        if (ui_scroll_to(ui_scroll() + (int)(s_speed * 2))) ui_paint();
        else s_speed = 0;
    }
}

static void move_focus(int step)
{
    const int view = g_height - FOOTER, before = ui_scroll();
    int next = s_focus < 0 && step < 0 ? ui_zone_count() - 1 : s_focus + step;
    if (next < 0 || next >= ui_zone_count()) next = s_focus < 0 ? 0 : s_focus;
    /* Text without a zone to choose: it scrolls first */
    if (step > 0 && next >= s_first_fixed && ui_scroll_to(before + view / 2)) next = s_focus;
    else if (step < 0 && s_focus <= 0 && ui_scroll_to(before - view / 2)) next = s_focus;
    else ui_focus(next);
    s_focus = next;
    ui_paint();
}

static void on_key(eos_key_t key)
{
    s_speed = 0;
    switch (key) {
        case EOS_KEY_DOWN:
        case EOS_KEY_NEXT:
        case EOS_KEY_TAB: move_focus(1); break;
        case EOS_KEY_UP:
        case EOS_KEY_PREV: move_focus(-1); break;
        case EOS_KEY_LEFT:
        case EOS_KEY_PAGE_UP: act(ACTION_PREVIOUS, 0); break;
        case EOS_KEY_RIGHT:
        case EOS_KEY_PAGE_DOWN: act(ACTION_NEXT, 0); break;
        case EOS_KEY_OK:
        case EOS_KEY_ENTER:
        case ' ':
            if (s_focus >= 0) act(s_actions[s_focus].action, s_actions[s_focus].argument);
            else move_focus(1);
            break;
        case EOS_KEY_BACK:
        case EOS_KEY_ESC:
        case EOS_KEY_BACKSPACE: act(ACTION_BACK, 0); break;
        default: break;
    }
}

static void run(void)
{
    s_loading_since = 0;
    if (*settings.course) open_course(false);
    else open_courses(false);
    while (s_running) {
        read_touch();
        eos_key_t key;
        /* The system turns touches into keys too: they have been handled above. */
        while (s_running && eos_key_read(&key, 0)) {
            if (!s_down && esp_timer_get_time() - s_touched_at > 150000) on_key(key);
        }
        if (s_tick_at && esp_timer_get_time() >= s_tick_at) {
            s_tick_at = 0;
            if (s_screen == SCREEN_QUIZ) quiz_tick();
            else if (s_screen == SCREEN_RESULT) result_tick();
        }
        if (s_dirty && s_running) build();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

static int slovingo_main(int argc, char **argv)
{
    if (eos_gfx_begin() != ESP_OK) {
        printf("Slovingo needs a display.\n");
        return 1;
    }
    eos_key_grab(true);
    g_width = eos_gfx_width();
    g_height = eos_gfx_height();
    int result = 1;
    if (ui_init()) {
        data_init();
        s_running = true;
        run();
        course_free();
        json_free(s_courses);
        data_end();
        result = 0;
    } else {
        printf("Not enough memory.\n");
    }
    ui_end();
    eos_gfx_end();
    return result;
}

EOS_APP(slovingo_main)
