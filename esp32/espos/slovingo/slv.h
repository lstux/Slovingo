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

/* ---- slv_art.c: the pictures (tools/gen_art.py) ---- */

#define SLV_ART(name) extern const lv_image_dsc_t slv_##name;
SLV_ART(theme_default) SLV_ART(theme_basics) SLV_ART(theme_family) SLV_ART(theme_house) SLV_ART(theme_food)
SLV_ART(theme_time) SLV_ART(theme_shopping) SLV_ART(theme_city) SLV_ART(theme_weather) SLV_ART(theme_mountains)
SLV_ART(theme_easter) SLV_ART(theme_animals) SLV_ART(theme_games) SLV_ART(theme_sea)
SLV_ART(hamster) SLV_ART(bear) SLV_ART(otter) SLV_ART(sheep) SLV_ART(badger) SLV_ART(eagle) SLV_ART(beaver)
SLV_ART(rabbit_face) SLV_ART(fox_face) SLV_ART(fire) SLV_ART(star)
SLV_ART(fox_happy) SLV_ART(fox_think) SLV_ART(fox_sad) SLV_ART(rabbit)

/* ---- progress.c ---- */

/** The best score of a sheet of the course, in percent, or -1 */
int slv_best(const char *sheet);
/** After a series. Counts the day too. @return true for a new best */
bool slv_record(const char *sheet, int percent);
/** Days played in a row, up to today */
int slv_streak(void);
void slv_last_sheet(const char *sheet);
bool slv_read_last_sheet(char *out, size_t size);

/* ---- ui.c: the widgets of every page ---- */

#define SLV_DONE 50             /* percent from which a sheet counts as done */

typedef struct {
    const char *key;            /* the "theme" of a sheet */
    const lv_image_dsc_t *icon;
    uint32_t color;
} slv_theme_t;

const slv_theme_t *slv_theme(const char *key);
lv_obj_t *slv_image(lv_obj_t *parent, const lv_image_dsc_t *picture);
/** A bar of @a done out of @a all */
lv_obj_t *slv_bar(lv_obj_t *parent, int width, int height, int done, int all, lv_color_t color);
/** A card of the theme that can be tapped, empty */
lv_obj_t *slv_tile(lv_obj_t *parent, int width, int height, uint32_t color, lv_event_cb_t clicked, int data);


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
/** What the quiz needs of the sheet shown */
const char *slv_sheet_id(void);
const slv_theme_t *slv_sheet_theme(void);
const cJSON *slv_cheers(void);
/** @return false when it is the last sheet */
bool slv_has_next_sheet(void);
void slv_next_sheet(void);

/* ---- quiz.c ---- */

/** @return how many of these exercises the app can play */
int slv_quiz_count(const cJSON *exercises);
/** Takes the exercises (deleted by slv_quiz_end()) and shows the first question. Display locked. */
void slv_quiz_start(cJSON *document, const char *title, lv_event_cb_t back);
/** Stops its timer and frees it. Display locked. */
void slv_quiz_end(void);
