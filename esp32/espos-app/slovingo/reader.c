/* A sheet, in pages: titles, texts, lists, dialogues, vocabulary and pictures. */
#include "screens.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eos_gfx.h"

#define MAX_SPEAKERS 8
#define MAX_PICTURES 8          /* fetched with the sheet */
#define COLOR_GLOSS 0x8AB4F8
#define COLOR_MINE 0x3A3326     /* what the player says */
#define FOX "🦊"

enum { DO_OPEN = ACTION_SCREEN, DO_OPEN_ALL, DO_EXERCISES };

enum { TITLE, PARAGRAPH, LIST_ITEM, LINE_OF_DIALOGUE, WORD, PICTURE };

typedef struct {
    uint8_t type;
    bool open;                  /* the translation of a word, the explanation of a line */
    int16_t number;             /* of the item in a numbered list, or 0 */
    json_node_t node;
    image_t image;              /* while its page is shown */
} item_t;

static json_t *s_sheet;
static item_t *s_items;
static int s_item_count;
static int *s_pages;            /* the first item of each page, then the number of items */
static int s_page_count, s_page;
static struct { char emoji[12]; char name[32]; } s_speakers[MAX_SPEAKERS];
static int s_speaker_count;

/* ---- Who speaks ---- */

static int add_speaker(const char *emoji, size_t length, const char *name)
{
    for (int i = 0; i < s_speaker_count; i++) {
        if (strlen(s_speakers[i].emoji) == length && memcmp(s_speakers[i].emoji, emoji, length) == 0) return i;
    }
    if (s_speaker_count == MAX_SPEAKERS || length >= sizeof(s_speakers[0].emoji)) return -1;
    memcpy(s_speakers[s_speaker_count].emoji, emoji, length);
    s_speakers[s_speaker_count].emoji[length] = 0;
    strlcpy(s_speakers[s_speaker_count].name, clean(name), sizeof(s_speakers[0].name));
    return s_speaker_count++;
}

/* The sheets present their characters in a list: "<emoji> Name, who it is". */
static void find_speakers(json_node_t blocks)
{
    s_speaker_count = 0;
    for (json_node_t block = json_first(s_sheet, blocks); block; block = json_next(s_sheet, block)) {
        if (strcmp(json_text(s_sheet, json_get(s_sheet, block, "t")), "list") != 0) continue;
        const json_node_t items = json_get(s_sheet, block, "items");
        for (json_node_t item = json_first(s_sheet, items); item; item = json_next(s_sheet, item)) {
            const char *text = json_text(s_sheet, item);
            const char *space = strchr(text, ' ');
            if ((uint8_t)text[0] < 0xF0 || !space) continue;
            char name[32];
            strlcpy(name, space + 1, sizeof(name));
            name[strcspn(name, ",(")] = 0;
            add_speaker(text, space - text, name);
        }
    }
}

static int speaker_of(json_node_t card)
{
    static const char *const KNOWN[][2] = {
        { FOX, "Toi" }, { "🐰", "Lapin" }, { "🐹", "Hamster" }, { "🐻", "Ours" }, { "🐑", "Mouton" }, { "🦔", "Hérisson" }, { "🦅", "Aigle" },
    };
    const char *emoji = json_text(s_sheet, json_get(s_sheet, card, "s"));
    if (!*emoji) return -1;
    const char *name = "";
    for (size_t i = 0; i < sizeof(KNOWN) / sizeof(KNOWN[0]); i++) {
        if (strcmp(KNOWN[i][0], emoji) == 0) name = KNOWN[i][1];
    }
    return add_speaker(emoji, strlen(emoji), name);
}

static bool is_fox(int speaker) { return speaker >= 0 && strcmp(s_speakers[speaker].emoji, FOX) == 0; }

/* The player's lines are on the right. Without the player, the speakers alternate. */
static bool is_on_right(int speaker)
{
    for (int i = 0; i < s_speaker_count; i++) {
        if (is_fox(i)) return is_fox(speaker);
    }
    return speaker >= 0 && speaker % 2 == 1;
}

/* ---- The pieces of a page ---- */

static void append(char *out, size_t size, const char *before, const char *text)
{
    const size_t used = strlen(out);
    if (used < size) snprintf(out + used, size - used, "%s%s%s", used ? "\n" : "", before, text);
}

static int dialogue(int y, const item_t *item, int number)
{
    static const uint32_t COLORS[] = { 0x64B5F6, 0x81C784, 0xBA68C8, 0xF06292, 0x4DD0E1, 0xFFF176, 0xA1887F, 0x90A4AE };
    static char text[700], more[1000];
    const int speaker = speaker_of(item->node);
    const bool right = is_on_right(speaker);
    const int width = (g_width - 2 * MARGIN) * (speaker >= 0 ? 88 : 100) / 100, x = right ? g_width - MARGIN - width : MARGIN;
    const int inner = width - 16;
    const char *line = clean(json_text(s_sheet, json_get(s_sheet, item->node, "x")));
    const char *translation = clean(json_text(s_sheet, json_get(s_sheet, item->node, "n")));
    if (speaker >= 0 && *s_speakers[speaker].name) snprintf(text, sizeof(text), "\1%s :\2 %s", s_speakers[speaker].name, line);
    else strlcpy(text, line, sizeof(text));

    more[0] = 0;
    const json_node_t gloss = json_get(s_sheet, item->node, "lit"), notes = json_get(s_sheet, item->node, "nt");
    if (item->open) {
        for (json_node_t n = json_first(s_sheet, gloss); n; n = json_next(s_sheet, n)) append(more, sizeof(more), "", clean(json_text(s_sheet, n)));
        for (json_node_t n = json_first(s_sheet, notes); n; n = json_next(s_sheet, n)) append(more, sizeof(more), "• ", clean(json_text(s_sheet, n)));
    }
    const int text_height = ui_text_height(text, &font_small, inner);
    const int translation_height = ui_text_height(translation, &font_small, inner);
    const int more_height = *more ? ui_text_height(more, &font_small, inner) + 4 : 0;
    const int height = text_height + translation_height + more_height + 8;
    const uint32_t color = right && is_fox(speaker) ? COLOR_MINE : COLOR_CARD;
    ui_box(x, y, width, height, 10, color, color);
    ui_text(x + 8, y + 4, inner, text, &font_small, UI_LEFT, UI_WHITE, is_fox(speaker) ? COLOR_ORANGE : COLORS[speaker < 0 ? 0 : speaker % 8]);
    ui_text(x + 8, y + 4 + text_height, inner, translation, &font_small, UI_LEFT, COLOR_DIM, COLOR_DIM);
    if (*more) ui_text(x + 8, y + 8 + text_height + translation_height, inner, more, &font_small, UI_LEFT, COLOR_GLOSS, COLOR_GLOSS);
    if (json_first(s_sheet, gloss) || json_first(s_sheet, notes)) {
        if (!item->open) {
            for (int i = 0; i < 3; i++) ui_box(x + width - 18 + 4 * i, y + 4, 3, 3, 1, COLOR_GLOSS, COLOR_GLOSS);
        }
        zone(x, y, width, height, DO_OPEN, number);
    }
    return height;
}

static int word(int y, const item_t *item, int number)
{
    static char rest[400];
    const int width = g_width - 2 * MARGIN, inner = width - 16;
    json_node_t cell = json_first(s_sheet, item->node);
    const char *first = clean(json_text(s_sheet, cell));
    rest[0] = 0;
    while ((cell = json_next(s_sheet, cell)) != 0) {
        const char *text = clean(json_text(s_sheet, cell));
        const size_t used = strlen(rest);
        if (*text) snprintf(rest + used, sizeof(rest) - used, "%s%s", used ? " – " : "", text);
    }
    /* The translation is beside the word when there is room, else under it. Hidden, it keeps its place, so that
     * nothing moves when it appears. */
    const int first_width = ui_text_width(first, &font_large), rest_width = ui_text_width(rest, &font_small);
    const bool beside = first_width + rest_width + 16 <= inner;
    const int first_height = ui_text_height(first, &font_large, inner), rest_height = beside ? 0 : ui_text_height(rest, &font_small, inner);
    const int height = first_height + rest_height + 8;
    const char *shown = item->open ? rest : "…";
    ui_box(MARGIN, y, width, height, 10, COLOR_CARD, COLOR_CARD);
    ui_text(MARGIN + 8, y + 4, inner, first, &font_large, UI_LEFT, UI_WHITE, UI_WHITE);
    if (beside) ui_text(g_width - MARGIN - 8 - ui_text_width(shown, &font_small), y + 9, inner, shown, &font_small, UI_LEFT, COLOR_DIM, COLOR_DIM);
    else ui_text(MARGIN + 8, y + 4 + first_height, inner, shown, &font_small, UI_LEFT, COLOR_DIM, COLOR_DIM);
    zone(MARGIN, y, width, height, DO_OPEN, number);
    return height;
}

static int picture(int y, const item_t *item)
{
    /* The size is known before the image is there. A larger one is divided by 2, 4... as when it is decoded. */
    int width = json_int(s_sheet, json_get(s_sheet, item->node, "w"), 224), height = json_int(s_sheet, json_get(s_sheet, item->node, "h"), 150);
    while (width > g_width - 2 * MARGIN) {
        width = (width + 1) / 2;
        height = (height + 1) / 2;
    }
    if (item->image.colors) {
        ui_image((g_width - item->image.width) / 2, y, &item->image);
    } else {
        ui_box((g_width - width) / 2, y, width, height, 8, COLOR_CARD, COLOR_CARD);
        ui_text((g_width - width) / 2, y + height / 2 - 10, width, "Image indisponible", &font_small, UI_CENTER, COLOR_DIM, COLOR_DIM);
    }
    return height + 4 + centered(y + height + 4, clean(json_text(s_sheet, json_get(s_sheet, item->node, "x"))), &font_small, COLOR_DIM);
}

static int draw_item(int y, int number)
{
    const item_t *item = &s_items[number];
    const int width = g_width - 2 * MARGIN;
    char mark[8];
    switch (item->type) {
        case TITLE:
            return ui_text(MARGIN, y, width, clean(json_text(s_sheet, json_get(s_sheet, item->node, "x"))), &font_large, UI_LEFT, COLOR_TITLE, UI_WHITE);
        case PARAGRAPH:
            return ui_text(MARGIN, y, width, clean(json_text(s_sheet, json_get(s_sheet, item->node, "x"))), &font_small, UI_LEFT, UI_WHITE, UI_WHITE);
        case LIST_ITEM:
            if (item->number) snprintf(mark, sizeof(mark), "%d.", item->number);
            else strcpy(mark, "•");
            ui_text(MARGIN, y, 24, mark, &font_small, UI_LEFT, COLOR_ORANGE, UI_WHITE);
            return ui_text(MARGIN + 24, y, width - 24, clean(json_text(s_sheet, item->node)), &font_small, UI_LEFT, UI_WHITE, UI_WHITE);
        case LINE_OF_DIALOGUE: return dialogue(y, item, number);
        case WORD: return word(y, item, number);
        default: return picture(y, item);
    }
}

/* ---- Pages ---- */

/* From the item @a first. @return the bottom of what was drawn, and where the next page starts */
static int draw_page(int first, int end, int *next)
{
    int y = MARGIN, number = first;
    bool words = false;
    for (; number < end; number++) {
        const ui_mark_t mark = ui_mark();
        int top = y;
        if (s_items[number].type == WORD && !words) {
            bool hidden = false;
            for (int i = first; i < end; i++) hidden = hidden || (s_items[i].type == WORD && !s_items[i].open);
            top += button(MARGIN, top, g_width - 2 * MARGIN, hidden ? "Afficher les traductions" : "Cacher les traductions", COLOR_BUTTON, NULL, DO_OPEN_ALL, hidden) + GAP;
        }
        const int bottom = top + draw_item(top, number);
        if (next && bottom > g_height - FOOTER && number > first) {
            ui_rollback(mark);
            break;
        }
        words = words || s_items[number].type == WORD;
        y = bottom + GAP;
    }
    /* A title stays with what follows it */
    if (next) {
        while (number < end && number > first + 1 && s_items[number - 1].type == TITLE) number--;
        *next = number;
    }
    return y;
}

static bool paginate(void)
{
    s_pages = malloc((s_item_count + 2) * sizeof(int));
    if (!s_pages) return false;
    s_page_count = 0;
    int first = 0;
    while (first < s_item_count) {
        s_pages[s_page_count++] = first;
        ui_clear(g_height - FOOTER);
        draw_page(first, s_item_count, &first);
    }
    s_pages[s_page_count] = s_item_count;
    return true;
}

static void free_images(void)
{
    for (int i = 0; i < s_item_count; i++) {
        if (s_items[i].image.colors) image_free(&s_items[i].image);
    }
}

static void open_page(int page)
{
    ui_clear(g_height - FOOTER);        /* the images may be there */
    free_images();
    s_page = page;
    for (int i = s_pages[page]; i < s_pages[page + 1]; i++) {
        if (s_items[i].type != PICTURE) continue;
        static char path[160];
        snprintf(path, sizeof(path), "/%s", json_text(s_sheet, json_get(s_sheet, s_items[i].node, "src")));
        load_image(path, g_width - 2 * MARGIN, 2000, &s_items[i].image);
    }
    show(SCREEN_READER);
}

/* ---- The sheet ---- */

static bool add_item(int type, json_node_t node, int number)
{
    if (s_item_count % 32 == 0) {
        item_t *larger = realloc(s_items, (s_item_count + 32) * sizeof(item_t));
        if (!larger) return false;
        s_items = larger;
    }
    s_items[s_item_count++] = (item_t){ .type = type, .node = node, .number = number };
    return true;
}

static bool list_items(json_node_t blocks)
{
    bool ok = true;
    for (json_node_t block = json_first(s_sheet, blocks); block && ok; block = json_next(s_sheet, block)) {
        const char *type = json_text(s_sheet, json_get(s_sheet, block, "t"));
        if (strcmp(type, "h") == 0) {
            ok = add_item(TITLE, block, 0);
        } else if (strcmp(type, "p") == 0) {
            if (*clean(json_text(s_sheet, json_get(s_sheet, block, "x")))) ok = add_item(PARAGRAPH, block, 0);
        } else if (strcmp(type, "card") == 0) {
            ok = add_item(LINE_OF_DIALOGUE, block, 0);
        } else if (strcmp(type, "img") == 0) {
            ok = add_item(PICTURE, block, 0);
        } else if (strcmp(type, "list") == 0) {
            const bool ordered = json_bool(s_sheet, json_get(s_sheet, block, "o"), false);
            int number = 0;
            for (json_node_t n = json_first(s_sheet, json_get(s_sheet, block, "items")); n && ok; n = json_next(s_sheet, n)) {
                ok = add_item(LIST_ITEM, n, ordered ? ++number : 0);
            }
        } else if (strcmp(type, "table") == 0) {
            for (json_node_t n = json_first(s_sheet, json_get(s_sheet, block, "rows")); n && ok; n = json_next(s_sheet, n)) ok = add_item(WORD, n, 0);
        }
    }
    return ok;
}

void reader_free(void)
{
    free_images();
    free(s_items);
    free(s_pages);
    json_free(s_sheet);
    s_items = NULL;
    s_pages = NULL;
    s_sheet = NULL;
    s_item_count = s_page_count = 0;
}

bool reader_open(void)
{
    static char path[160];
    reader_free();
    snprintf(path, sizeof(path), "/sheets/%s.json", g_sheets[g_sheet].id);
    s_sheet = load_json(path, false, false);
    if (!s_sheet) {
        refresh();
        return false;
    }
    const json_node_t blocks = json_get(s_sheet, json_root(s_sheet), "blocks");
    find_speakers(blocks);
    if (!list_items(blocks) || !paginate() || !s_page_count) {
        reader_free();
        refresh();
        return false;
    }
    /* The pictures come now, to be there later without the network */
    int pictures = 0;
    for (int i = 0; i < s_item_count && pictures < MAX_PICTURES; i++) {
        if (s_items[i].type != PICTURE) continue;
        char *data;
        size_t size;
        pictures++;
        snprintf(path, sizeof(path), "/%s", json_text(s_sheet, json_get(s_sheet, s_items[i].node, "src")));
        if (data_is_kept(path)) continue;
        if (!load_file(path, false, true, &data, &size)) break;
        free(data);
    }
    open_page(0);
    return true;
}

void reader_build(void)
{
    static char text[32];
    int y = draw_page(s_pages[s_page], s_pages[s_page + 1], NULL);
    if (s_page + 1 == s_page_count && g_sheets[g_sheet].exercises) {
        y += button(MARGIN, y, g_width - 2 * MARGIN, "Exercices", COLOR_EXERCISES, NULL, DO_EXERCISES, 0) + GAP;
    }
    snprintf(text, sizeof(text), "%d/%d", s_page + 1, s_page_count);
    footer(y, text, s_page > 0, s_page + 1 < s_page_count);
}

void reader_action(int action, int argument)
{
    switch (action) {
        case ACTION_PREVIOUS:
            if (s_page > 0) open_page(s_page - 1);
            break;
        case ACTION_NEXT:
            if (s_page + 1 < s_page_count) open_page(s_page + 1);
            break;
        case DO_OPEN:
            s_items[argument].open = !s_items[argument].open;
            refresh();
            break;
        case DO_OPEN_ALL:
            for (int i = 0; i < s_item_count; i++) {
                if (s_items[i].type == WORD) s_items[i].open = argument;
            }
            refresh();
            break;
        case DO_EXERCISES:
            if (quiz_start()) {
                reader_free();
                show(SCREEN_QUIZ);
            }
            break;
    }
}
