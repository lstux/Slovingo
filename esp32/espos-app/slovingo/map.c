/* The way of the player through the course, on its picture. */
#include "screens.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_STEPS 24
#define NODE 24
#define CURRENT_NODE 30

enum { DO_STEP = ACTION_SCREEN, DO_LIST, DO_CONTINUE };
enum { FUTURE, REACHED, STARTED, CURRENT, DONE };

static json_t *s_map;
static image_t s_picture;
static int s_picture_width, s_picture_height;
static struct { int group, state, x, y; bool done, started, final; } s_steps[MAX_STEPS];
static int s_count, s_current, s_done, s_total;

/* The largest picture that fits: { "src", "w", "h" } */
static json_node_t choose_picture(void)
{
    const json_node_t root = json_root(s_map);
    json_node_t best = 0;
    s_picture_width = s_picture_height = 0;
    for (json_node_t bg = json_first(s_map, json_get(s_map, root, "bgs")); bg; bg = json_next(s_map, bg)) {
        const int width = json_int(s_map, json_get(s_map, bg, "w"), 0), height = json_int(s_map, json_get(s_map, bg, "h"), 0);
        if (height <= s_picture_height || height > g_height || width > g_width - 60) continue;
        best = bg;
        s_picture_width = width;
        s_picture_height = height;
    }
    if (!best) {
        s_picture_height = g_height;
        s_picture_width = g_height * 9 / 16;
        if (s_picture_width > g_width - 60) s_picture_width = g_width - 60;
    }
    return best;
}

void map_free(void)
{
    json_free(s_map);
    s_map = NULL;
    if (s_picture.colors) image_free(&s_picture);
    s_count = 0;
}

bool map_load(bool again)
{
    static char path[160];
    if (g_width < 240) return false;
    s_map = load_json("/map.json", again, true);
    const json_node_t steps = json_get(s_map, json_root(s_map), "steps");
    for (json_node_t step = json_first(s_map, steps); step && s_count < MAX_STEPS; step = json_next(s_map, step)) s_count++;
    if (!s_count) {
        map_free();
        return false;
    }
    const json_node_t bg = choose_picture();
    if (bg) {
        snprintf(path, sizeof(path), "/%s", json_text(s_map, json_get(s_map, bg, "src")));
        load_image(path, s_picture_width, s_picture_height, &s_picture);
    }
    return true;
}

/*
 * As on the web page: a series is done at the average of the course (85 %), the other steps from DONE_PERCENT, and
 * the last one when all the others are. The player can go one step after the last one that is done.
 */
static void compute(void)
{
    const json_node_t root = json_root(s_map);
    const int threshold = json_int(s_map, json_get(s_map, root, "threshold"), 85);
    json_node_t step = json_first(s_map, json_get(s_map, root, "steps"));
    bool all = true;
    for (int i = 0; i < s_count; i++, step = json_next(s_map, step)) {
        const char *type = json_text(s_map, json_get(s_map, step, "t"));
        int sum = 0, count = 0, sheets = 0;
        s_steps[i].group = -1;
        s_steps[i].started = false;
        s_steps[i].final = strcmp(type, "final") == 0;
        for (json_node_t id = json_first(s_map, json_get(s_map, step, "s")); id; id = json_next(s_map, id)) {
            sheets++;
            for (int j = 0; j < g_sheet_count; j++) {
                const sheet_t *sheet = &g_sheets[j];
                if (strcmp(sheet->id, json_text(s_map, id)) != 0) continue;
                if (s_steps[i].group < 0) s_steps[i].group = sheet->group;
                if (sheet->best >= 0) s_steps[i].started = true;
                if (sheet->exercises) {
                    count++;
                    sum += sheet->best > 0 ? sheet->best : 0;
                }
                break;
            }
        }
        s_steps[i].done = strcmp(type, "series") == 0 ? count && sum / count >= threshold : !count || sum / count >= DONE_PERCENT;
        if (s_steps[i].final) s_steps[i].done = sheets > 0;
        else all = all && s_steps[i].done;

        const int margin = CURRENT_NODE / 2 + 1;
        int x = json_int(s_map, json_get(s_map, step, "x"), 50) * s_picture_width / 100;
        int y = json_int(s_map, json_get(s_map, step, "y"), 50) * s_picture_height / 100;
        x = x < margin ? margin : x > s_picture_width - margin ? s_picture_width - margin : x;
        y = y < margin ? margin : y > s_picture_height - margin ? s_picture_height - margin : y;
        s_steps[i].x = g_width - s_picture_width + x;
        s_steps[i].y = (g_height - s_picture_height) / 2 + y;
    }
    int last = -1;
    s_current = -1;
    s_done = s_total = 0;
    for (int i = 0; i < s_count; i++) {
        if (s_steps[i].final) s_steps[i].done = s_steps[i].done && all;
        else s_total++;
        if (s_steps[i].done) last = i;
        if (s_steps[i].done && !s_steps[i].final) s_done++;
        if (!s_steps[i].done && !s_steps[i].final && s_current < 0) s_current = i;
    }
    if (s_current < 0) s_current = s_count - 1;
    for (int i = 0; i < s_count; i++) {
        s_steps[i].state = s_steps[i].done ? DONE : i == s_current ? CURRENT : i > last + 1 ? FUTURE : s_steps[i].started ? STARTED : REACHED;
    }
}

static void panel(int width)
{
    static char text[96];
    const json_node_t step = json_at(s_map, json_get(s_map, json_root(s_map), "steps"), s_current);
    const char *title = clean(json_text(s_map, json_get(s_map, step, "title")));
    const bool narrow = width < 120;
    const font_t *font = narrow || ui_text_height(title, &font_large, width) > 2 * font_large.line_height ? &font_small : &font_large;
    int y = MARGIN;
    if (narrow) {
        snprintf(text, sizeof(text), "%d/%d", s_done, s_total);
        ui_image(MARGIN + (width - fox_neutral_40.width) / 2, y, &fox_neutral_40);
        y += fox_neutral_40.height + GAP;
        y += ui_text(MARGIN, y, width, title, font, UI_CENTER, UI_WHITE, UI_WHITE);
        y += ui_text(MARGIN, y, width, text, &font_small, UI_CENTER, COLOR_DIM, COLOR_DIM) + 2;
    } else {
        snprintf(text, sizeof(text), "%d / %d étapes", s_done, s_total);
        ui_image(MARGIN, y, &fox_neutral_40);
        ui_text(MARGIN + fox_neutral_40.width + 8, y + 10, width - fox_neutral_40.width - 8, text, &font_small, UI_LEFT, COLOR_DIM, COLOR_DIM);
        y += fox_neutral_40.height + GAP;
        y += ui_text(MARGIN, y, width, title, font, UI_CENTER, UI_WHITE, UI_WHITE) + 2;
    }
    y += progress_bar(MARGIN, y, width, s_total ? s_done * 100 / s_total : 0) + GAP;
    y += button(MARGIN, y, width, narrow ? "▶" : "Continuer", COLOR_READ, NULL, DO_CONTINUE, 0) + GAP;
    y += button(MARGIN, y, width, narrow ? "☰" : "Liste", COLOR_BUTTON, NULL, DO_LIST, 0) + GAP;
}

void map_build(void)
{
    static const uint32_t COLORS[] = { [FUTURE] = 0x39424E, [REACHED] = 0x4A6FA5, [STARTED] = 0x1F6FEB, [CURRENT] = 0xF9A825, [DONE] = 0x2E7D32 };
    char text[16];
    compute();
    panel(g_width - s_picture_width - 2 * MARGIN);
    footer(0, NULL, false, false);
    const int left = g_width - s_picture_width;
    ui_box(left, 0, s_picture_width, g_height, 0, 0x1C3A2E, 0x1C3A2E);
    if (s_picture.colors) ui_image(left, (g_height - s_picture_height) / 2, &s_picture);
    for (int i = 0; i + 1 < s_count; i++) ui_line(s_steps[i].x, s_steps[i].y, s_steps[i + 1].x, s_steps[i + 1].y, 3, 0xD9C27A);
    for (int i = 0; i < s_count; i++) {
        const int state = s_steps[i].state, size = state == CURRENT ? CURRENT_NODE : NODE, border = state == CURRENT ? 3 : 2;
        const int x = s_steps[i].x - size / 2, y = s_steps[i].y - size / 2;
        const uint32_t edge = state == FUTURE ? 0x6B7480 : UI_WHITE;
        ui_box(x, y, size, size, size / 2, edge, edge);
        ui_box(x + border, y + border, size - 2 * border, size - 2 * border, size / 2, COLORS[state], COLORS[state]);
        if (state == DONE) strcpy(text, "✓");
        else if (s_steps[i].final) strcpy(text, "⌂");
        else snprintf(text, sizeof(text), "%d", i + 1);
        ui_text(x, y + (size - font_small.line_height) / 2, size, text, &font_small, UI_CENTER, UI_WHITE, UI_WHITE);
        zone(x - 2, y - 2, size + 4, size + 4, DO_STEP, i);
    }
}

void map_action(int action, int argument)
{
    if (action == DO_LIST) {
        show(SCREEN_GROUPS);
    } else if (action == DO_STEP || action == DO_CONTINUE) {
        const int group = s_steps[action == DO_STEP ? argument : s_current].group;
        if (group < 0) return;
        g_group = group;
        show(SCREEN_SHEETS);
    }
}
