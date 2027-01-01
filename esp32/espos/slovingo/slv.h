/* Slovingo for EspOS: what the parts of the app share. */
#pragma once

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "eos_app.h"
#include "eos_lv.h"
#include "cJSON.h"

#define SLV_SITE "https://lstux.github.io/Slovingo/"
#define SLV_URL 192
#define SLV_TEXT 900

LV_FONT_DECLARE(slv_font_text)
LV_FONT_DECLARE(slv_font_title)
LV_FONT_DECLARE(slv_font_big)

#define SLV_PAPER lv_color_hex(0x17211f)
#define SLV_CARD lv_color_hex(0x25332f)
#define SLV_PANEL lv_color_hex(0x1f2b28)
#define SLV_MUTED lv_color_hex(0x93a8a2)
#define SLV_GREEN lv_color_hex(0x2bb08a)
#define SLV_RED lv_color_hex(0xd8584a)
#define SLV_GAP 14

/* ---- data.c: the course, its cache, its texts ---- */

/** The folder of the course export, "…/api/", or "" when none is chosen */
extern char slv_course[SLV_URL];
/** Keeps the choice */
void slv_choose_course(const char *url);

/**
 * A file of the course ("index.json", "sheets/x.json") or of the site: received when the network answers, otherwise
 * taken from what was kept. Blocks: not from a callback. @return to cJSON_Delete(), or NULL
 */
cJSON *slv_json(const char *base, const char *name);
/** A picture of the course, decoded. @return RGB565 pixels to free(), or NULL */
uint16_t *slv_picture(const char *name, int *width, int *height);

/** The text of a member, "" when there is none */
const char *slv_str(const cJSON *object, const char *name);
/** Copies what the fonts can draw, and puts the name of the player for [USER_NAME] */
void slv_clean(const char *from, char *out, size_t size);

/* ---- ui.c: the widgets of every page ---- */

/** Empties the screen, with a title and a "back" button. @return the scrollable body */
lv_obj_t *slv_page(const char *title, lv_event_cb_t back);
lv_obj_t *slv_label(lv_obj_t *parent, const char *text, const lv_font_t *font, lv_color_t color);
/** A button of the whole width, or of its content when @a width is 0 */
lv_obj_t *slv_button(lv_obj_t *parent, const char *text, int width, lv_event_cb_t clicked, int data);
/** A card that stacks what is put in it */
lv_obj_t *slv_panel(lv_obj_t *parent, lv_color_t color);
/** A row that wraps */
lv_obj_t *slv_row(lv_obj_t *parent);
int slv_width(void);            /* of the body */

/* ---- slovingo.c ---- */

typedef enum { SLV_COURSES, SLV_SERIES, SLV_SHEETS, SLV_READ, SLV_QUIZ, SLV_QUIT } slv_where_t;

/** Asks the main loop for another page: what callbacks do, as loading takes a while */
void slv_go(slv_where_t where, int arg);

/* ---- quiz.c ---- */

/** @return how many of these exercises the app can play */
int slv_quiz_count(const cJSON *exercises);
/** Takes the exercises (deleted by slv_quiz_end()) and shows the first question. Display locked. */
void slv_quiz_start(cJSON *document, const char *title, lv_event_cb_t back);
/** Stops its timer and frees it. Display locked. */
void slv_quiz_end(void);
