/*
 * Slovingo for EspOS, on the boards with a large touch display: the courses of the Slovingo engine, read and
 * practised. The callbacks only say where to go (slv_go()); the main loop loads, then builds the page.
 */
#include "slv.h"

#include "eos_input.h"

#define MOST_PICTURES 12

static volatile slv_where_t s_wanted;
static volatile int s_wanted_arg;
static volatile bool s_moving;

static cJSON *s_courses, *s_index, *s_sheet, *s_exercises;
static slv_where_t s_where;
static int s_series_first;          /* in the sheets of the index */
static int s_sheet_at;

static uint16_t *s_pixels[MOST_PICTURES];
static lv_image_dsc_t s_images[MOST_PICTURES];
static int s_picture_count;

void slv_go(slv_where_t where, int arg)
{
    s_wanted = where;
    s_wanted_arg = arg;
    s_moving = true;
}

static void to_courses(lv_event_t *event) { slv_go(SLV_COURSES, 0); }
static void to_series(lv_event_t *event) { slv_go(SLV_SERIES, 0); }
static void to_sheets(lv_event_t *event) { slv_go(SLV_SHEETS, s_series_first); }
static void to_reading(lv_event_t *event) { slv_go(SLV_READ, s_sheet_at); }
static void to_quiz(lv_event_t *event) { slv_go(SLV_QUIZ, 0); }
static void to_next(lv_event_t *event) { slv_go(SLV_READ, s_sheet_at + 1); }
static void series_chosen(lv_event_t *event) { slv_go(SLV_SHEETS, (intptr_t)lv_event_get_user_data(event)); }
static void sheet_chosen(lv_event_t *event) { slv_go(SLV_READ, (intptr_t)lv_event_get_user_data(event)); }

/* ---- Courses ---- */

static void course_chosen(lv_event_t *event)
{
    const cJSON *course = cJSON_GetArrayItem(cJSON_GetObjectItem(s_courses, "courses"), (intptr_t)lv_event_get_user_data(event));
    char url[SLV_URL];
    const char *api = slv_str(course, "api");
    const size_t length = strlen(api);
    /* "sk-fr-kids/api/index.json": the course is its folder */
    snprintf(url, sizeof(url), "%s%.*s", SLV_SITE, (int)(length > 10 && !strcmp(api + length - 10, "index.json") ? length - 10 : length), api);
    slv_choose_course(url);
    cJSON_Delete(s_index);
    s_index = NULL;
    slv_go(SLV_SERIES, 0);
}

static void show_courses(void)
{
    lv_obj_t *body = slv_page("Choisis ton cours", slv_course[0] ? to_series : NULL);
    const cJSON *list = cJSON_GetObjectItem(s_courses, "courses");
    if (!cJSON_GetArraySize(list)) slv_label(body, "La liste des cours n'a pas pu être lue.\nVérifie le Wi-Fi.", &slv_font_title, SLV_RED);
    lv_obj_t *row = slv_row(body);
    for (int i = 0; i < cJSON_GetArraySize(list); i++) {
        const cJSON *course = cJSON_GetArrayItem(list, i);
        if (!*slv_str(course, "api")) continue;
        char text[200], title[96], group[64];
        slv_clean(slv_str(course, "title"), title, sizeof(title));
        slv_clean(slv_str(course, "group_label"), group, sizeof(group));
        snprintf(text, sizeof(text), "%s\n%s", title, group);
        slv_button(row, text, (slv_width() - SLV_GAP) / 2, course_chosen, i);
    }
}

/* ---- Series and sheets ---- */

static const cJSON *sheet_entry(int i) { return cJSON_GetArrayItem(cJSON_GetObjectItem(s_index, "sheets"), i); }
static int sheet_count(void) { return cJSON_GetArraySize(cJSON_GetObjectItem(s_index, "sheets")); }

/* The sheets of one series follow each other */
static bool same_series(int a, int b)
{
    return !strcmp(slv_str(sheet_entry(a), "cat"), slv_str(sheet_entry(b), "cat"))
        && !strcmp(slv_str(sheet_entry(a), "sub"), slv_str(sheet_entry(b), "sub"));
}

static void series_name(int first, char *out, size_t size)
{
    const cJSON *entry = sheet_entry(first);
    const char *name = slv_str(entry, "sub_label"), *category = slv_str(entry, "cat");
    if (!*name) name = !strcmp(category, "introduction") ? "Introduction" : !strcmp(category, "annexes") ? "Annexes" : category;
    slv_clean(name, out, size);
}

static void show_series(void)
{
    char title[96];
    slv_clean(slv_str(s_index, "title"), title, sizeof(title));
    lv_obj_t *body = slv_page(s_index ? title : "Slovingo", NULL);
    if (!s_index) slv_label(body, "Ce cours n'a pas pu être lu.\nVérifie le Wi-Fi.", &slv_font_title, SLV_RED);
    lv_obj_t *row = slv_row(body);
    for (int i = 0; i < sheet_count();) {
        int n = 1;
        while (i + n < sheet_count() && same_series(i, i + n)) n++;
        char name[96], text[128];
        series_name(i, name, sizeof(name));
        snprintf(text, sizeof(text), "%s\n%d fiche%s", name, n, n > 1 ? "s" : "");
        slv_button(row, text, (slv_width() - 2 * SLV_GAP) / 3, series_chosen, i);
        i += n;
    }
    slv_button(body, "Changer de cours", 0, to_courses, 0);
}

static void show_sheets(void)
{
    char name[96];
    series_name(s_series_first, name, sizeof(name));
    lv_obj_t *body = slv_page(name, to_series);
    for (int i = s_series_first; i < sheet_count() && same_series(s_series_first, i); i++) {
        char title[160];
        slv_clean(slv_str(sheet_entry(i), "title"), title, sizeof(title));
        slv_button(body, title, slv_width(), sheet_chosen, i);
    }
}

/* ---- Reading ---- */

static lv_obj_t *paragraph(lv_obj_t *parent, const char *raw, const lv_font_t *font, lv_color_t color)
{
    static char text[2 * SLV_TEXT];
    slv_clean(raw, text, sizeof(text));
    lv_obj_t *label = slv_label(parent, text, font, color);
    lv_obj_set_width(label, lv_pct(100));
    return label;
}

/* A tap on a card shows or hides the word by word and the notes */
static void card_tapped(lv_event_t *event)
{
    lv_obj_t *more = lv_event_get_user_data(event);
    lv_obj_set_hidden(more, !lv_obj_is_hidden(more));
}

static const char *speaker(const char *emoji)
{
    static const char *const names[][2] = {
        { "🦊", "" }, { "🐰", "Lapin" }, { "🐹", "Hamster" }, { "🐻", "Ours" }, { "🦦", "Loutre" },
        { "🐑", "Mouton" }, { "🦡", "Blaireau" }, { "🦅", "Aigle" }, { "🦫", "Castor" },
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (!strncmp(emoji, names[i][0], strlen(names[i][0]))) return names[i][1][0] ? names[i][1] : "Toi";
    }
    return "";
}

static void card(lv_obj_t *body, const cJSON *block)
{
    const char *who = speaker(slv_str(block, "s"));
    const bool mine = !strcmp(who, "Toi");
    lv_obj_t *panel = slv_panel(body, mine ? lv_color_hex(0x2a4540) : SLV_PANEL);
    if (*who) slv_label(panel, who, &slv_font_text, mine ? SLV_GREEN : lv_color_hex(0xe0a75a));
    paragraph(panel, slv_str(block, "x"), &slv_font_title, lv_color_white());
    paragraph(panel, slv_str(block, "n"), &slv_font_text, SLV_MUTED);
    const cJSON *literal = cJSON_GetObjectItem(block, "lit"), *notes = cJSON_GetObjectItem(block, "nt");
    if (!cJSON_GetArraySize(literal) && !cJSON_GetArraySize(notes)) return;
    lv_obj_t *more = slv_panel(panel, SLV_CARD);
    for (int i = 0; i < cJSON_GetArraySize(literal); i++) {
        const char *x = cJSON_GetStringValue(cJSON_GetArrayItem(literal, i));
        if (x) paragraph(more, x, &slv_font_text, lv_color_white());
    }
    for (int i = 0; i < cJSON_GetArraySize(notes); i++) {
        const char *x = cJSON_GetStringValue(cJSON_GetArrayItem(notes, i));
        if (x) paragraph(more, x, &slv_font_text, SLV_MUTED);
    }
    lv_obj_set_hidden(more, true);
    lv_obj_set_clickable(panel, true);
    lv_obj_add_event_cb(panel, card_tapped, LV_EVENT_CLICKED, more);
}

static void table(lv_obj_t *body, const cJSON *block)
{
    const cJSON *rows = cJSON_GetObjectItem(block, "rows");
    for (int i = 0; i < cJSON_GetArraySize(rows); i++) {
        const cJSON *cells = cJSON_GetArrayItem(rows, i);
        lv_obj_t *panel = slv_panel(body, SLV_PANEL);
        for (int j = 0; j < cJSON_GetArraySize(cells); j++) {
            const char *x = cJSON_GetStringValue(cJSON_GetArrayItem(cells, j));
            if (x && *x) paragraph(panel, x, j ? &slv_font_text : &slv_font_title, j ? SLV_MUTED : lv_color_white());
        }
    }
}

static void list(lv_obj_t *body, const cJSON *block)
{
    const cJSON *items = cJSON_GetObjectItem(block, "items");
    const bool ordered = cJSON_IsTrue(cJSON_GetObjectItem(block, "o"));
    for (int i = 0; i < cJSON_GetArraySize(items); i++) {
        const char *x = cJSON_GetStringValue(cJSON_GetArrayItem(items, i));
        char line[SLV_TEXT];
        if (ordered) snprintf(line, sizeof(line), "%d. %s", i + 1, x ? x : "");
        else snprintf(line, sizeof(line), "•  %s", x ? x : "");
        paragraph(body, line, &slv_font_text, lv_color_white());
    }
}

/* Twice its size: they are made for small displays */
static void picture(lv_obj_t *body, const cJSON *block, int i)
{
    lv_obj_t *image = lv_image_create(body);
    lv_image_set_src(image, &s_images[i]);
    lv_obj_set_size(image, 2 * s_images[i].header.w, 2 * s_images[i].header.h);
    lv_image_set_inner_align(image, LV_IMAGE_ALIGN_STRETCH);
    if (*slv_str(block, "x")) paragraph(body, slv_str(block, "x"), &slv_font_text, SLV_MUTED);
}

static void forget_pictures(void)
{
    for (int i = 0; i < s_picture_count; i++) {
        lv_image_cache_drop(&s_images[i]);
        free(s_pixels[i]);
    }
    s_picture_count = 0;
}

/* Before the page is built, as it takes a while */
static void load_pictures(void)
{
    const cJSON *blocks = cJSON_GetObjectItem(s_sheet, "blocks");
    for (int i = 0; i < cJSON_GetArraySize(blocks) && s_picture_count < MOST_PICTURES; i++) {
        const cJSON *block = cJSON_GetArrayItem(blocks, i);
        if (strcmp(slv_str(block, "t"), "img")) continue;
        int width, height;
        uint16_t *pixels = slv_picture(slv_str(block, "src"), &width, &height);
        if (!pixels) continue;
        s_pixels[s_picture_count] = pixels;
        s_images[s_picture_count] = (lv_image_dsc_t){
            .header = { .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = width, .h = height, .stride = width * 2 },
            .data_size = (uint32_t)(width * height * 2), .data = (const uint8_t *)pixels,
        };
        s_picture_count++;
    }
}

static void show_reading(void)
{
    char title[160];
    slv_clean(slv_str(sheet_entry(s_sheet_at), "title"), title, sizeof(title));
    lv_obj_t *body = slv_page(title, to_sheets);
    if (!s_sheet) slv_label(body, "Cette fiche n'a pas pu être lue.", &slv_font_title, SLV_RED);
    const cJSON *blocks = cJSON_GetObjectItem(s_sheet, "blocks");
    int pictures = 0;
    for (int i = 0; i < cJSON_GetArraySize(blocks); i++) {
        const cJSON *block = cJSON_GetArrayItem(blocks, i);
        const char *type = slv_str(block, "t");
        if (!strcmp(type, "h")) paragraph(body, slv_str(block, "x"), &slv_font_title, SLV_GREEN);
        else if (!strcmp(type, "p") && strcmp(slv_str(block, "x"), "[ASK_USER_NAME]")) paragraph(body, slv_str(block, "x"), &slv_font_text, lv_color_white());
        else if (!strcmp(type, "card")) card(body, block);
        else if (!strcmp(type, "table")) table(body, block);
        else if (!strcmp(type, "list")) list(body, block);
        else if (!strcmp(type, "img") && pictures < s_picture_count) picture(body, block, pictures++);
    }
    lv_obj_t *row = slv_row(body);
    const int count = slv_quiz_count(s_exercises);
    if (count) slv_button(row, "Exercices", (slv_width() - SLV_GAP) / 2, to_quiz, 0);
    if (s_sheet_at + 1 < sheet_count()) slv_button(row, "Fiche suivante", (slv_width() - SLV_GAP) / 2, to_next, 0);
}

/* ---- Moving ---- */

static void message(const char *text)
{
    eos_display_lock();
    slv_label(slv_page("Slovingo", NULL), text, &slv_font_title, SLV_MUTED);
    eos_display_unlock();
}

/* Loads what the page needs, without the display lock, then builds it with it */
static void move(slv_where_t where, int arg)
{
    eos_display_lock();
    slv_quiz_end();
    eos_display_unlock();
    if (where != SLV_QUIZ && where != SLV_SERIES && where != SLV_SHEETS) message("Chargement...");

    if (where == SLV_SERIES && !s_index) {
        message("Chargement du cours...");
        s_index = slv_course[0] ? slv_json(slv_course, "index.json") : NULL;
        if (!slv_course[0]) where = SLV_COURSES;
    }
    if (where == SLV_COURSES && !s_courses) s_courses = slv_json(SLV_SITE, "courses.json");
    if (where == SLV_SHEETS) s_series_first = arg;
    cJSON *quiz = NULL;
    if (where == SLV_READ || where == SLV_QUIZ) {
        if (where == SLV_READ) s_sheet_at = arg;
        char name[160];
        const char *id = slv_str(sheet_entry(s_sheet_at), "id");
        const bool has_exercises = cJSON_GetArraySize(cJSON_GetObjectItem(sheet_entry(s_sheet_at), "ex")) > 0;
        snprintf(name, sizeof(name), "exercises/%s.json", id);
        if (where == SLV_QUIZ) quiz = slv_json(slv_course, name);
        else {
            cJSON_Delete(s_exercises);
            s_exercises = has_exercises ? slv_json(slv_course, name) : NULL;
            cJSON_Delete(s_sheet);
            snprintf(name, sizeof(name), "sheets/%s.json", id);
            s_sheet = slv_json(slv_course, name);
        }
    }

    eos_display_lock();
    if (where != SLV_QUIZ) {
        lv_obj_clean(lv_screen_active());       /* before the pictures it shows are freed */
        forget_pictures();
    }
    eos_display_unlock();
    if (where == SLV_READ) load_pictures();

    eos_display_lock();
    s_where = where;
    if (where == SLV_COURSES) show_courses();
    else if (where == SLV_SERIES) show_series();
    else if (where == SLV_SHEETS) show_sheets();
    else if (where == SLV_READ) show_reading();
    else if (quiz) slv_quiz_start(quiz, "Exercices", to_reading);
    else show_reading();
    eos_display_unlock();
}

/* Esc or B: one page up */
static void back(void)
{
    if (s_where == SLV_QUIZ) slv_go(SLV_READ, s_sheet_at);
    else if (s_where == SLV_READ) slv_go(SLV_SHEETS, s_series_first);
    else if (s_where == SLV_SHEETS || s_where == SLV_COURSES) slv_go(SLV_SERIES, 0);
    else slv_go(SLV_QUIT, 0);
}

static int slovingo_main(int argc, char **argv)
{
    if (!eos_lv_begin()) {
        printf("slovingo: this board cannot lend LVGL to apps\n");
        return 1;
    }
    /* Nothing stays from an earlier run: the app is loaded anew */
    if (eos_config_get("slv_course", slv_course, sizeof(slv_course)) != ESP_OK) slv_course[0] = 0;
    slv_go(slv_course[0] ? SLV_SERIES : SLV_COURSES, 0);
    for (;;) {
        if (s_moving) {
            s_moving = false;
            if (s_wanted == SLV_QUIT) break;
            move(s_wanted, s_wanted_arg);
        }
        eos_key_t key;
        if (eos_key_read(&key, 50) && key == EOS_KEY_BACK) back();
    }
    eos_display_lock();
    slv_quiz_end();
    lv_obj_clean(lv_screen_active());
    forget_pictures();
    eos_display_unlock();
    eos_lv_end();
    cJSON_Delete(s_courses);
    cJSON_Delete(s_index);
    cJSON_Delete(s_sheet);
    cJSON_Delete(s_exercises);
    return 0;
}

EOS_APP(slovingo_main)
