#include "ui.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "eos_gfx.h"

#define MAX_SHAPES 420
#define MAX_ZONES 72
#define TEXT_SIZE 24000
#define FRAME_WIDTH 3
#define BAND_ROWS 24

enum { BOX, TEXT, IMAGE, LINE };

typedef struct {
    uint8_t type;
    uint8_t radius;             /* BOX. LINE: width */
    bool fixed;
    bool other;                 /* TEXT: starts with the other colour */
    int16_t x, y, width, height;
    uint16_t color, color2;
    union {
        struct { const char *text; const font_t *font; uint16_t length; };
        const image_t *image;
        struct { int16_t x0, y0, x1, y1; };
    };
} shape_t;

typedef struct { int16_t x, y, width, height; bool fixed; } zone_t;

static shape_t *s_shapes;
static zone_t *s_zones;
static char *s_text;
static uint16_t *s_band;
static int s_shape_count, s_zone_count, s_text_used;
static int s_width, s_height, s_view, s_content, s_scroll, s_focus = -1, s_press = -1;
static bool s_fixed;
/* The band being drawn */
static int s_top, s_bottom;

static uint16_t rgb565(uint32_t c) { return EOS_RGB(c >> 16 & 0xFF, c >> 8 & 0xFF, c & 0xFF); }

static int min(int a, int b) { return a < b ? a : b; }
static int max(int a, int b) { return a > b ? a : b; }

bool ui_init(void)
{
    s_width = eos_gfx_width();
    s_height = eos_gfx_height();
    /* In one block: the system puts the large ones in the PSRAM, and keeps the internal RAM for WiFi and downloads */
    s_shapes = malloc(MAX_SHAPES * sizeof(shape_t) + MAX_ZONES * sizeof(zone_t) + TEXT_SIZE);
    s_band = malloc(s_width * BAND_ROWS * sizeof(uint16_t));
    s_zones = (zone_t *)(s_shapes + MAX_SHAPES);
    s_text = (char *)(s_zones + MAX_ZONES);
    if (s_shapes && s_band) return true;
    ui_end();
    return false;
}

void ui_end(void)
{
    free(s_shapes);
    free(s_band);
    s_shapes = NULL;
    s_zones = NULL;
    s_text = NULL;
    s_band = NULL;
}

void ui_clear(int view_height)
{
    s_shape_count = s_zone_count = s_text_used = 0;
    s_view = view_height;
    s_fixed = false;
    s_focus = s_press = -1;
}

void ui_fixed(void) { s_fixed = true; }

ui_mark_t ui_mark(void) { return (ui_mark_t){ s_shape_count, s_text_used, s_zone_count }; }

void ui_rollback(ui_mark_t mark)
{
    s_shape_count = mark.shapes;
    s_text_used = mark.text;
    s_zone_count = mark.zones;
}

/* ---- Characters ---- */

uint32_t ui_next_char(const char **text)
{
    const uint8_t *s = (const uint8_t *)*text;
    if (!*s) return 0;
    const int length = *s < 0x80 ? 1 : (*s & 0xE0) == 0xC0 ? 2 : (*s & 0xF0) == 0xE0 ? 3 : (*s & 0xF8) == 0xF0 ? 4 : 0;
    if (!length) {
        ++*text;
        return 0xFFFD;
    }
    uint32_t c = length == 1 ? *s : *s & (0x7F >> length);
    for (int i = 1; i < length; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            *text += i;
            return 0xFFFD;
        }
        c = c << 6 | (s[i] & 0x3F);
    }
    *text += length;
    return c;
}

static int glyph_index(uint32_t c)
{
    if (c >= 0x20 && c <= 0x7E) return c - 0x20;
    if (c >= 0xA0 && c <= 0x17F) return c - 0xA0 + 0x5F;
    for (int i = 0; i < font_extra_count; i++) {
        if (font_extras[i] == c) return 0x5F + 0xE0 + i;
    }
    return -1;
}

bool ui_has_char(uint32_t c) { return glyph_index(c) >= 0; }

/* In 1/16 of a pixel */
static int advance(const font_t *font, uint32_t c)
{
    const int index = glyph_index(c);
    return index < 0 ? 0 : font->glyphs[index].advance;
}

int ui_text_width(const char *text, const font_t *font)
{
    int width = 0;
    uint32_t c;
    while ((c = ui_next_char(&text)) != 0) width += advance(font, c);
    return (width + 15) / 16;
}

/* The end of the line that starts at @a text, and where the next one starts */
static const char *cut_line(const char *text, const font_t *font, int width, const char **next, int *line_width)
{
    const char *end = NULL;     /* after the last word that fits */
    int used = 0, used_at_end = 0;
    const char *p = text;
    while (true) {
        const char *before = p;
        const uint32_t c = ui_next_char(&p);
        if (c == 0 || c == '\n') {
            *next = p;
            *line_width = (used + 15) / 16;
            return before;
        }
        if (c == ' ') {
            end = before;
            used_at_end = used;
            *next = p;
        }
        used += advance(font, c);
        if (used > width * 16 && c != ' ' && before > text) {
            if (!end) {         /* a word wider than the line */
                end = before;
                used_at_end = used - advance(font, c);
                *next = before;
            }
            *line_width = (used_at_end + 15) / 16;
            return end;
        }
    }
}

int ui_text_height(const char *text, const font_t *font, int width)
{
    int lines = 0;
    while (*text) {
        const char *next;
        int line_width;
        cut_line(text, font, width, &next, &line_width);
        lines++;
        text = next;
    }
    return lines * font->line_height;
}

/* ---- The list ---- */

static shape_t *add(int type, int x, int y, int width, int height)
{
    static shape_t spare;
    shape_t *shape = s_shape_count < MAX_SHAPES ? &s_shapes[s_shape_count++] : &spare;
    memset(shape, 0, sizeof(*shape));
    shape->type = type;
    shape->fixed = s_fixed;
    shape->x = x;
    shape->y = y;
    shape->width = width;
    shape->height = height;
    return shape;
}

void ui_box(int x, int y, int width, int height, int radius, uint32_t top, uint32_t bottom)
{
    shape_t *shape = add(BOX, x, y, width, height);
    shape->radius = min(radius, min(width, height) / 2);
    shape->color = rgb565(top);
    shape->color2 = rgb565(bottom);
}

int ui_text(int x, int y, int width, const char *text, const font_t *font, ui_align_t align, uint32_t color, uint32_t other)
{
    const size_t size = strlen(text) + 1;
    if (s_text_used + size > TEXT_SIZE) return 0;
    char *copy = memcpy(s_text + s_text_used, text, size);
    s_text_used += size;
    const int start = y;
    bool in_other = false;
    while (*copy) {
        const char *next;
        int line_width;
        const char *end = cut_line(copy, font, width, &next, &line_width);
        shape_t *shape = add(TEXT, align == UI_CENTER ? x + (width - line_width) / 2 : x, y, line_width, font->line_height);
        shape->text = copy;
        shape->length = end - copy;
        shape->font = font;
        shape->color = rgb565(color);
        shape->color2 = rgb565(other);
        shape->other = in_other;
        for (const char *p = copy; p < next; p++) {
            if (*p == 1) in_other = true;
            if (*p == 2) in_other = false;
        }
        copy = (char *)next;
        y += font->line_height;
    }
    return y - start;
}

void ui_image(int x, int y, const image_t *image) { add(IMAGE, x, y, image->width, image->height)->image = image; }

void ui_line(int x0, int y0, int x1, int y1, int width, uint32_t color)
{
    const int margin = width / 2 + 1;
    shape_t *shape = add(LINE, min(x0, x1) - margin, min(y0, y1) - margin, abs(x1 - x0) + 2 * margin + 1, abs(y1 - y0) + 2 * margin + 1);
    shape->x0 = x0;
    shape->y0 = y0;
    shape->x1 = x1;
    shape->y1 = y1;
    shape->radius = width;
    shape->color = rgb565(color);
}

int ui_zone(int x, int y, int width, int height)
{
    if (s_zone_count == MAX_ZONES) return -1;
    s_zones[s_zone_count] = (zone_t){ x, y, width, height, s_fixed };
    return s_zone_count++;
}

int ui_zone_count(void) { return s_zone_count; }

int ui_zone_at(int x, int y)
{
    for (int i = s_zone_count - 1; i >= 0; i--) {
        const zone_t *zone = &s_zones[i];
        if (!zone->fixed && y >= s_view) continue;
        const int top = zone->fixed ? zone->y : zone->y - s_scroll;
        if (x >= zone->x && x < zone->x + zone->width && y >= top && y < top + zone->height) return i;
    }
    return -1;
}

/* ---- Scrolling ---- */

int ui_scroll(void) { return s_scroll; }

bool ui_scroll_to(int position)
{
    position = max(0, min(position, s_content - s_view));
    if (position == s_scroll) return false;
    s_scroll = position;
    return true;
}

void ui_content_height(int height)
{
    s_content = height;
    ui_scroll_to(s_scroll);
}

void ui_focus(int zone)
{
    s_focus = zone < s_zone_count ? zone : -1;
    if (s_focus < 0 || s_zones[s_focus].fixed) return;
    const zone_t *z = &s_zones[s_focus];
    if (z->y - 8 < s_scroll) ui_scroll_to(z->y - 8);
    else if (z->y + z->height + 8 > s_scroll + s_view) ui_scroll_to(z->y + z->height + 8 - s_view);
}

void ui_press(int zone) { s_press = zone; }

/* ---- Drawing ---- */

/* @param level 0 (below) to 255 (above) */
static uint16_t mix(uint16_t below, uint16_t above, int level)
{
    if (level >= 255) return above;
    if (level <= 0) return below;
    /* The three parts in one number, with room between them */
    const uint32_t a = (above | (uint32_t)above << 16) & 0x07E0F81F, b = (below | (uint32_t)below << 16) & 0x07E0F81F;
    const uint32_t weight = (level + 4) >> 3;
    const uint32_t c = ((a * weight + b * (32 - weight)) >> 5) & 0x07E0F81F;
    return c | c >> 16;
}

static uint16_t *row_of(int y) { return s_band + (y - s_top) * s_width; }

static void draw_box(const shape_t *shape, int y0, int first, int last)
{
    const int radius = shape->radius;
    const int left = max(shape->x, 0), right = min(shape->x + shape->width, s_width);
    for (int y = first; y < last; y++) {
        const int row = y - y0;
        uint16_t color = shape->color;
        if (shape->color != shape->color2) color = mix(shape->color, shape->color2, row * 255 / max(shape->height - 1, 1));
        uint16_t *out = row_of(y);
        /* How far the row is from the straight part of the sides */
        const int near = row < radius ? radius - row : row >= shape->height - radius ? row - (shape->height - radius) + 1 : 0;
        if (!near) {
            for (int x = left; x < right; x++) out[x] = color;
            continue;
        }
        const float dy = near - 0.5f;
        for (int x = left; x < right; x++) {
            const int column = x - shape->x;
            const int side = column < radius ? radius - column : column >= shape->width - radius ? column - (shape->width - radius) + 1 : 0;
            if (!side) {
                out[x] = color;
                continue;
            }
            const float dx = side - 0.5f;
            const float inside = radius + 0.5f - sqrtf(dx * dx + dy * dy);
            if (inside > 0) out[x] = mix(out[x], color, inside >= 1 ? 255 : (int)(inside * 255));
        }
    }
}

static void draw_text(const shape_t *shape, int y0, int first, int last)
{
    const font_t *font = shape->font;
    int pen = shape->x * 16;
    uint16_t color = shape->other ? shape->color2 : shape->color;
    const char *p = shape->text, *end = p + shape->length;
    while (p < end) {
        const uint32_t c = ui_next_char(&p);
        if (c == 1) color = shape->color2;
        if (c == 2) color = shape->color;
        const int index = glyph_index(c);
        if (index < 0) continue;
        const glyph_t *glyph = &font->glyphs[index];
        const uint8_t *image = font->bitmaps + glyph->bitmap;
        const int x = (pen + 8) / 16 + glyph->x, y = y0 + glyph->y;
        for (int row = max(y, first); row < min(y + glyph->height, last); row++) {
            uint16_t *out = row_of(row);
            for (int column = max(x, 0); column < min(x + glyph->width, s_width); column++) {
                const int i = (row - y) * glyph->width + column - x;
                const int level = i & 1 ? image[i >> 1] & 0x0F : image[i >> 1] >> 4;
                if (level) out[column] = mix(out[column], color, level * 17);
            }
        }
        pen += glyph->advance;
    }
}

static void draw_image(const shape_t *shape, int y0, int first, int last)
{
    const image_t *image = shape->image;
    const int left = max(shape->x, 0), right = min(shape->x + image->width, s_width);
    if (left >= right) return;
    for (int y = first; y < last; y++) {
        uint16_t *out = row_of(y);
        const int start = (y - y0) * image->width - shape->x;
        if (!image->alpha) {
            memcpy(out + left, image->colors + start + left, (right - left) * sizeof(uint16_t));
            continue;
        }
        for (int x = left; x < right; x++) out[x] = mix(out[x], image->colors[start + x], image->alpha[start + x]);
    }
}

static void draw_line(const shape_t *shape, int y0, int first, int last)
{
    const float half = shape->radius / 2.0f;
    const float dx = shape->x1 - shape->x0, dy = shape->y1 - shape->y0;
    const float length = dx * dx + dy * dy;
    const int shift = y0 - shape->y;
    for (int y = first; y < last; y++) {
        uint16_t *out = row_of(y);
        const float py = y - shift - shape->y0;
        for (int x = max(shape->x, 0); x < min(shape->x + shape->width, s_width); x++) {
            const float px = x - shape->x0;
            float along = length > 0 ? (px * dx + py * dy) / length : 0;
            along = along < 0 ? 0 : along > 1 ? 1 : along;
            const float ex = px - along * dx, ey = py - along * dy;
            const float inside = half + 0.5f - sqrtf(ex * ex + ey * ey);
            if (inside > 0) out[x] = mix(out[x], shape->color, inside >= 1 ? 255 : (int)(inside * 255));
        }
    }
}

/* The frame of the zone chosen with the keys, or a veil on the one under the finger */
static void draw_zone(const zone_t *zone, bool frame)
{
    const uint16_t color = rgb565(frame ? 0xFFD54F : UI_WHITE);
    const int top = (zone->fixed ? zone->y : zone->y - s_scroll), bottom = top + zone->height;
    const int limit = zone->fixed ? s_height : s_view;
    for (int y = max(top, s_top); y < min(min(bottom, limit), s_bottom); y++) {
        uint16_t *out = row_of(y);
        const bool edge = y < top + FRAME_WIDTH || y >= bottom - FRAME_WIDTH;
        for (int x = max(zone->x, 0); x < min(zone->x + zone->width, s_width); x++) {
            if (!frame) out[x] = mix(out[x], color, 48);
            else if (edge || x < zone->x + FRAME_WIDTH || x >= zone->x + zone->width - FRAME_WIDTH) out[x] = color;
        }
    }
}

static void draw_scroll_bar(void)
{
    if (s_content <= s_view) return;
    const int length = max(s_view * s_view / s_content, 16);
    const int top = (s_view - length) * s_scroll / (s_content - s_view);
    const uint16_t color = rgb565(0x5A6472);
    for (int y = max(top, s_top); y < min(top + length, s_bottom); y++) {
        uint16_t *out = row_of(y);
        out[s_width - 1] = out[s_width - 2] = color;
    }
}

void ui_paint_rows(int from, int to)
{
    const uint16_t background = rgb565(UI_BACKGROUND);
    from = max(from, 0);
    to = min(to, s_height);
    for (s_top = from; s_top < to; s_top = s_bottom) {
        s_bottom = min(s_top + BAND_ROWS, to);
        for (int i = 0; i < (s_bottom - s_top) * s_width; i++) s_band[i] = background;
        for (int i = 0; i < s_shape_count; i++) {
            const shape_t *shape = &s_shapes[i];
            const int y0 = shape->fixed ? shape->y : shape->y - s_scroll;
            const int first = max(y0, s_top);
            const int last = min(min(y0 + shape->height, shape->fixed ? s_height : s_view), s_bottom);
            if (first >= last) continue;
            switch (shape->type) {
                case BOX: draw_box(shape, y0, first, last); break;
                case TEXT: draw_text(shape, y0, first, last); break;
                case IMAGE: draw_image(shape, y0, first, last); break;
                case LINE: draw_line(shape, y0, first, last); break;
            }
        }
        draw_scroll_bar();
        if (s_focus >= 0) draw_zone(&s_zones[s_focus], true);
        if (s_press >= 0) draw_zone(&s_zones[s_press], false);
        eos_gfx_bitmap(0, s_top, s_width, s_bottom - s_top, s_band);
    }
}

void ui_paint(void) { ui_paint_rows(0, s_height); }
