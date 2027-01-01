/* The widgets that the pages are made of. All of it with the display locked. */
#include "slv.h"

#define HEADER 76

static void quit(lv_event_t *event) { slv_go(SLV_QUIT, 0); }

const slv_theme_t *slv_theme(const char *key)
{
    static const slv_theme_t themes[] = {
        { "default", &slv_theme_default, 0x2c4a63 }, { "basics", &slv_theme_basics, 0x8a6400 },
        { "family", &slv_theme_family, 0x7c2b47 }, { "house", &slv_theme_house, 0x365a75 },
        { "food", &slv_theme_food, 0x9c3d17 }, { "time", &slv_theme_time, 0x0e5378 },
        { "shopping", &slv_theme_shopping, 0x8c2359 }, { "city", &slv_theme_city, 0x1250a8 },
        { "weather", &slv_theme_weather, 0x3a53a0 }, { "mountains", &slv_theme_mountains, 0x226040 },
        { "easter", &slv_theme_easter, 0x5a3b8f }, { "animals", &slv_theme_animals, 0x86550f },
        { "games", &slv_theme_games, 0x476b00 }, { "sea", &slv_theme_sea, 0x0b6a66 },
    };
    for (size_t i = 1; i < sizeof(themes) / sizeof(themes[0]); i++) {
        if (!strcmp(themes[i].key, key)) return &themes[i];
    }
    return &themes[0];
}

lv_obj_t *slv_image(lv_obj_t *parent, const lv_image_dsc_t *picture)
{
    lv_obj_t *image = lv_image_create(parent);
    lv_image_set_src(image, picture);
    return image;
}

lv_obj_t *slv_bar(lv_obj_t *parent, int width, int height, int done, int all, lv_color_t color)
{
    lv_obj_t *bar = lv_bar_create(parent);
    lv_obj_set_size(bar, width, height);
    lv_bar_set_range(bar, 0, all > 0 ? all : 1);
    lv_bar_set_value(bar, done, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_40, 0);
    lv_obj_set_style_bg_color(bar, color, LV_PART_INDICATOR);
    lv_obj_set_clickable(bar, false);
    return bar;
}

/* Lighter at the top, and darker while touched */
lv_obj_t *slv_tile(lv_obj_t *parent, int width, int height, uint32_t color, lv_event_cb_t clicked, int data)
{
    lv_obj_t *tile = lv_button_create(parent);
    lv_obj_remove_style_all(tile);
    lv_obj_set_size(tile, width, height);
    lv_obj_set_style_radius(tile, 18, 0);
    lv_obj_set_style_bg_color(tile, lv_color_hex(color), 0);
    lv_obj_set_style_bg_grad_color(tile, lv_color_darken(lv_color_hex(color), 90), 0);
    lv_obj_set_style_bg_grad_dir(tile, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(tile, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_set_scrollable(tile, false);
    lv_obj_add_event_cb(tile, clicked, LV_EVENT_CLICKED, (void *)(intptr_t)data);
    return tile;
}

int slv_width(void) { return lv_obj_get_width(lv_screen_active()) - 2 * SLV_GAP; }

lv_obj_t *slv_label(lv_obj_t *parent, const char *text, const lv_font_t *font, lv_color_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_label_set_text(label, text);
    return label;
}

lv_obj_t *slv_button(lv_obj_t *parent, const char *text, int width, lv_event_cb_t clicked, int data)
{
    lv_obj_t *button = lv_button_create(parent);
    lv_obj_set_size(button, width ? width : LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(button, 14, 0);
    lv_obj_set_style_bg_color(button, SLV_CARD, 0);
    lv_obj_set_style_shadow_width(button, 0, 0);
    lv_obj_set_style_pad_top(button, 14, 0);
    lv_obj_set_style_pad_bottom(button, 14, 0);
    lv_obj_set_style_pad_left(button, 18, 0);
    lv_obj_set_style_pad_right(button, 18, 0);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, (void *)(intptr_t)data);
    lv_obj_t *label = slv_label(button, text, &slv_font_text, lv_color_white());
    if (width) {
        lv_obj_set_width(label, width - 36);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_center(label);
    return button;
}

static lv_obj_t *box(lv_obj_t *parent, int width, int height)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, width, height);
    return o;
}

lv_obj_t *slv_panel(lv_obj_t *parent, lv_color_t color)
{
    lv_obj_t *panel = box(parent, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(panel, color, 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel, 14, 0);
    lv_obj_set_style_pad_top(panel, 12, 0);
    lv_obj_set_style_pad_bottom(panel, 12, 0);
    lv_obj_set_style_pad_left(panel, 16, 0);
    lv_obj_set_style_pad_right(panel, 16, 0);
    lv_obj_set_style_pad_row(panel, 6, 0);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(panel, false);
    return panel;
}

lv_obj_t *slv_row(lv_obj_t *parent)
{
    lv_obj_t *row = box(parent, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_pad_row(row, SLV_GAP, 0);
    lv_obj_set_style_pad_column(row, SLV_GAP, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_scrollable(row, false);
    return row;
}

lv_obj_t *slv_page(const char *title, lv_event_cb_t back)
{
    lv_obj_t *screen = lv_screen_active();
    lv_obj_clean(screen);
    lv_obj_set_style_bg_color(screen, SLV_PAPER, 0);
    lv_obj_set_style_text_font(screen, &slv_font_text, 0);
    lv_obj_set_scrollable(screen, false);
    lv_obj_update_layout(screen);
    const int width = lv_obj_get_width(screen), height = lv_obj_get_height(screen);

    lv_obj_t *button = slv_button(screen, back ? "Retour" : "Quitter", 0, back ? back : quit, 0);
    lv_obj_align(button, LV_ALIGN_TOP_RIGHT, -SLV_GAP, 10);
    lv_obj_t *label = slv_label(screen, title, &slv_font_title, lv_color_white());
    lv_obj_set_width(label, width - 180);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(label, lv_font_get_line_height(&slv_font_title));
    lv_obj_set_pos(label, SLV_GAP, 20);

    lv_obj_t *body = box(screen, width, height - HEADER);
    lv_obj_set_pos(body, 0, HEADER);
    lv_obj_set_style_pad_left(body, SLV_GAP, 0);
    lv_obj_set_style_pad_right(body, SLV_GAP, 0);
    lv_obj_set_style_pad_bottom(body, SLV_GAP, 0);
    lv_obj_set_style_pad_row(body, SLV_GAP, 0);
    lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
    return body;
}
