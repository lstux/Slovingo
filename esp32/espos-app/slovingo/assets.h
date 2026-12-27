#pragma once
#include <stdint.h>

typedef struct {
    uint32_t bitmap : 20;       /* position in the font's bitmaps, 4 bits per pixel without padding between the rows */
    uint32_t advance : 12;      /* in 1/16 of a pixel */
    uint8_t width, height;
    int8_t x, y;                /* of the image, from the top left of the line */
} glyph_t;

typedef struct {
    const glyph_t *glyphs;      /* U+0020 to U+007E, U+00A0 to U+017F, then font_extras */
    const uint8_t *bitmaps;
    int line_height;
} font_t;

typedef struct {
    int width, height;
    const uint16_t *colors;     /* RGB565 */
    const uint8_t *alpha;       /* NULL when opaque */
} image_t;

extern const font_t font_small, font_large;
extern const uint16_t font_extras[];
extern const int font_extra_count;

extern const image_t fox_neutral_40, fox_happy_40, fox_sad_40, fox_happy_64, fox_sad_64, rabbit_happy_64;
extern const image_t theme_default, theme_basics, theme_family, theme_house, theme_food, theme_time, theme_shopping,
    theme_city, theme_weather, theme_mountains, theme_easter, theme_animals, theme_games, theme_sea;
