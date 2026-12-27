/*
 * What is on the screen: a list of shapes, texts and images, drawn in bands so that nothing flickers and no
 * copy of the whole screen is needed.
 *
 * A screen is built again from its state after each change: ui_clear(), then the functions below, then ui_paint().
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "assets.h"

#define UI_WHITE 0xFFFFFF
#define UI_BACKGROUND 0x101418

typedef enum { UI_LEFT, UI_CENTER } ui_align_t;

/** @return false when there is no memory */
bool ui_init(void);
void ui_end(void);

/** Forgets everything. What follows scrolls, inside the first @a view_height pixels of the screen. */
void ui_clear(int view_height);
/** What follows no longer scrolls: footer, map... */
void ui_fixed(void);
/** While measuring, ui_mark() and ui_rollback() around the calls remove what they added. */
typedef struct { int shapes, text, zones; } ui_mark_t;
ui_mark_t ui_mark(void);
void ui_rollback(ui_mark_t mark);

/** A filled rectangle with round corners, from the colour @a top to @a bottom. Colours are 0xRRGGBB. */
void ui_box(int x, int y, int width, int height, int radius, uint32_t top, uint32_t bottom);
/** The text on as many lines as needed. What is between the characters 1 and 2 has the colour @a other. @return the height */
int ui_text(int x, int y, int width, const char *text, const font_t *font, ui_align_t align, uint32_t color, uint32_t other);
int ui_text_height(const char *text, const font_t *font, int width);
/** On one line */
int ui_text_width(const char *text, const font_t *font);
/** The image has to stay valid until the next ui_clear(). */
void ui_image(int x, int y, const image_t *image);
void ui_line(int x0, int y0, int x1, int y1, int width, uint32_t color);

/** A place to touch. They are numbered in the order of the calls. @return the number */
int ui_zone(int x, int y, int width, int height);
int ui_zone_count(void);
/** @return the zone at this place of the screen, or -1 */
int ui_zone_at(int x, int y);
/** The zone chosen with the keys has a frame. -1: none. Scrolls to show it. */
void ui_focus(int zone);
/** The zone under the finger is lighter. -1: none */
void ui_press(int zone);

/** The height of what scrolls */
void ui_content_height(int height);
int ui_scroll(void);
/** @return false when it was already there */
bool ui_scroll_to(int position);

void ui_paint(void);
/** Only these rows of the screen */
void ui_paint_rows(int from, int to);

/** Reads one UTF-8 character, 0 at the end */
uint32_t ui_next_char(const char **text);
bool ui_has_char(uint32_t c);
