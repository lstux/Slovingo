/* What the files of the module share: the pieces that the screens are made of, and the way from one to the other. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "data.h"
#include "json.h"
#include "ui.h"

#define MARGIN 4
#define GAP 5
#define FOOTER 38

#define COLOR_BUTTON 0x34405A
#define COLOR_READ 0x1F4E79
#define COLOR_EXERCISES 0x8A4B08
#define COLOR_WARNING 0x5A3A3A
#define COLOR_CARD 0x23272E
#define COLOR_PROMPT 0x1B2A41
#define COLOR_TITLE 0x4FC3F7
#define COLOR_DIM 0xA0A7B0
#define COLOR_GOLD 0xFFD54F
#define COLOR_ORANGE 0xFFB74D
#define COLOR_RIGHT 0x2E7D32
#define COLOR_WRONG 0xC62828

#define DONE_PERCENT 50         /* from this score a sheet counts as done */

typedef enum { SCREEN_COURSES, SCREEN_MAP, SCREEN_GROUPS, SCREEN_SHEETS, SCREEN_SHEET, SCREEN_READER, SCREEN_QUIZ, SCREEN_RESULT, SCREEN_ERROR } screen_t;

/* What touching a zone does. Each screen handles its own numbers, from ACTION_SCREEN. */
enum { ACTION_BACK, ACTION_PREVIOUS, ACTION_NEXT, ACTION_SCREEN };

typedef struct {
    json_node_t node;           /* in the index */
    const char *id;
    int group;
    int best;                   /* -1: never done */
    int exercises;              /* those that this module can play */
} sheet_t;

typedef struct {
    const char *category, *series;
    char label[48];
    int theme;
    int count, done;
} group_t;

extern int g_width, g_height;
extern json_t *g_index;
extern sheet_t *g_sheets;
extern int g_sheet_count, g_sheet;          /* the open one */
extern group_t *g_groups;
extern int g_group_count, g_group;

/* ---- slovingo.c ---- */

/** Shows a screen from its top. */
void show(screen_t screen);
/** Builds the screen again, where it is. */
void refresh(void);
/** Calls tick() of the screen after this time. 0: no longer */
void call_later(int ms);
/** Reads a file with the loading screen. On failure, shows the reason unless @a quiet. */
bool load_file(const char *path, bool again, bool quiet, char **data, size_t *size);
json_t *load_json(const char *path, bool again, bool quiet);
/** An image to free with image_free(). */
bool load_image(const char *path, int max_width, int max_height, image_t *image);
void image_free(image_t *image);

/** Without what the fonts lack, and with the name of the player. @return a text valid until 7 other calls */
const char *clean(const char *text);
/** The part of a title after the dash */
const char *title_end(const char *title);
int random_below(int limit);
void shuffle(int *values, int count);

/* ---- Pieces. They return the height. ---- */

void zone(int x, int y, int width, int height, int action, int argument);
int button(int x, int y, int width, const char *text, uint32_t color, const image_t *icon, int action, int argument);
int button_height(int width, const char *text, const image_t *icon);
/** Text in the middle of the screen */
int centered(int y, const char *text, const font_t *font, uint32_t color);
int progress_bar(int x, int y, int width, int percent);
/** An image and a text beside it */
int heading(int y, const image_t *image, const char *text, const font_t *font);
/** The bar at the bottom. After it, nothing scrolls. */
void footer(int content_height, const char *text, bool previous, bool next);

/* ---- The screens: what they show, and what touching a zone does ---- */

void map_build(void);
void map_action(int action, int argument);
/** @return false when the course has no map, or the screen no room for it */
bool map_load(bool again);
void map_free(void);

bool reader_open(void);
void reader_build(void);
void reader_action(int action, int argument);
void reader_free(void);

bool quiz_start(void);
void quiz_build(void);
void quiz_action(int action, int argument);
void quiz_tick(void);
void quiz_free(void);
void result_build(void);
void result_action(int action, int argument);
void result_tick(void);
