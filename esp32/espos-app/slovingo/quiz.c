/* The exercises of a sheet, then the score. */
#include "screens.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_timer.h"

#define MAX_QUESTIONS 100
#define MAX_CHOICES 4
#define MAX_WORDS 20            /* of a sentence to put in order */
#define MAX_CHIPS 24            /* with those that don't belong to it */
#define MAX_PAIRS 4
#define AFTER_RIGHT_MS 1000
#define AFTER_WRONG_MS 2000
#define FLASH_MS 450
#define COLOR_SELECTED 0x1F6FEB
#define COLOR_USED 0x1C2027

enum { DO_ANSWER = ACTION_SCREEN, DO_CHIP, DO_RESET, DO_LEFT, DO_RIGHT, DO_AGAIN, DO_NEXT_SHEET, DO_CLOSE };
enum { CHOICE, ORDER, MATCH };

static json_t *s_exercises;
static int s_questions[MAX_QUESTIONS];      /* nodes, in a random order */
static int s_question_count, s_question, s_score;

/* The question */
static int s_kind;
static const image_t *s_mood;
static bool s_answered;
static char s_prompt[700];
static const char *s_hint;
static const char *s_choices[MAX_CHOICES];
static int s_choice_count, s_right, s_chosen;
static const char *s_words[MAX_CHIPS];      /* the sentence, then the other words */
static int s_word_count, s_chip_count;
static int s_chips[MAX_CHIPS];              /* the words as shown */
static int s_picked[MAX_WORDS], s_picked_count;
static const char *s_left[MAX_PAIRS], *s_other[MAX_PAIRS];
static int s_pair_count, s_pairs[MAX_PAIRS];        /* the right column as shown */
static int s_selected, s_linked, s_errors, s_flash;

/* The result */
static const char *s_cheer, *s_cheer_translation;
static int s_before, s_days;
static bool s_record;
static int64_t s_party_since;

static const char *text_of(json_node_t exercise, const char *key) { return json_text(s_exercises, json_get(s_exercises, exercise, key)); }

/* ---- The questions ---- */

/* The words of the sentence come first in the list. @return their number: the others are there to mislead */
static int sentence_length(json_node_t exercise)
{
    const char *sentence = text_of(exercise, "l2");
    const json_node_t words = json_get(s_exercises, exercise, "tokens_l2");
    int count = 0;
    for (json_node_t node = json_first(s_exercises, words); node; node = json_next(s_exercises, node)) {
        /* The spaces may differ */
        for (const char *c = json_text(s_exercises, node); *c; c++) {
            if (*c == ' ') continue;
            while (*sentence == ' ') sentence++;
            if (*sentence++ != *c) return json_count(s_exercises, words);
        }
        count++;
        while (*sentence == ' ') sentence++;
        if (!*sentence) return count;
    }
    return count;
}

static bool can_play(json_node_t exercise)
{
    const char *type = text_of(exercise, "type");
    if (strcmp(type, "qcm") == 0 || strcmp(type, "fill-blank") == 0) return true;
    if (strcmp(type, "order") == 0) {
        const int length = sentence_length(exercise);
        return length > 1 && length <= MAX_WORDS;
    }
    if (strcmp(type, "match") == 0) {
        const int count = json_count(s_exercises, json_get(s_exercises, exercise, "l1"));
        return count >= 3 && count == json_count(s_exercises, json_get(s_exercises, exercise, "l2"));
    }
    return false;
}

/* The right one first, then those of the list */
static void set_choices(const char *right, json_node_t others)
{
    const char *all[MAX_CHOICES];
    int order[MAX_CHOICES];
    s_choice_count = 0;
    all[s_choice_count++] = right;
    for (json_node_t node = json_first(s_exercises, others); node && s_choice_count < MAX_CHOICES; node = json_next(s_exercises, node)) {
        const char *text = json_text(s_exercises, node);
        bool known = !*text;
        for (int i = 0; i < s_choice_count; i++) known = known || strcmp(all[i], text) == 0;
        if (!known) all[s_choice_count++] = text;
    }
    for (int i = 0; i < s_choice_count; i++) order[i] = i;
    shuffle(order, s_choice_count);
    for (int i = 0; i < s_choice_count; i++) {
        s_choices[i] = all[order[i]];
        if (order[i] == 0) s_right = i;
    }
}

static bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c & 0x80); }

/* The place of the missing word: the one that starts at the word number @a index (from 1), else the first whole word */
static const char *find_blank(const char *sentence, const char *missing, int index)
{
    const size_t length = strlen(missing);
    if (!length) return NULL;
    const char *found = NULL;
    int word = 0;
    for (const char *p = sentence; *p; p++) {
        if (*p != ' ' && (p == sentence || p[-1] == ' ')) word++;
        if (strncmp(p, missing, length) != 0) continue;
        if ((p > sentence && is_letter(p[-1])) || is_letter(p[length])) continue;
        if (!found) found = p;
        if (word == index) return p;
    }
    return found ? found : strstr(sentence, missing);
}

static void open_question(void)
{
    const json_node_t exercise = s_questions[s_question];
    const char *type = text_of(exercise, "type");
    s_answered = false;
    s_hint = "";
    s_mood = &fox_neutral_40;
    s_kind = CHOICE;
    s_chosen = -1;
    if (strcmp(type, "qcm") == 0) {
        const bool to_slovak = random_below(2);
        strlcpy(s_prompt, clean(text_of(exercise, to_slovak ? "l1" : "l2")), sizeof(s_prompt));
        set_choices(text_of(exercise, to_slovak ? "l2" : "l1"), json_get(s_exercises, exercise, to_slovak ? "choices_l2" : "choices_l1"));
    } else if (strcmp(type, "fill-blank") == 0) {
        const char *sentence = text_of(exercise, "l2"), *missing = text_of(exercise, "missing_l2");
        const char *blank = find_blank(sentence, missing, json_int(s_exercises, json_get(s_exercises, exercise, "blank_index_l2"), 0));
        static char text[700];
        if (blank) snprintf(text, sizeof(text), "%.*s_____%s", (int)(blank - sentence), sentence, blank + strlen(missing));
        else snprintf(text, sizeof(text), "%s _____", sentence);
        strlcpy(s_prompt, clean(text), sizeof(s_prompt));
        if (json_bool(s_exercises, json_get(s_exercises, exercise, "show_translation"), true)) s_hint = text_of(exercise, "l1");
        set_choices(missing, json_get(s_exercises, exercise, "choices_l2"));
    } else if (strcmp(type, "order") == 0) {
        s_kind = ORDER;
        s_hint = "Remets les mots dans l'ordre";
        strlcpy(s_prompt, clean(text_of(exercise, "l1")), sizeof(s_prompt));
        s_word_count = sentence_length(exercise);
        s_chip_count = s_picked_count = 0;
        for (json_node_t node = json_first(s_exercises, json_get(s_exercises, exercise, "tokens_l2")); node && s_chip_count < MAX_CHIPS;
             node = json_next(s_exercises, node)) {
            s_chips[s_chip_count] = s_chip_count;
            s_words[s_chip_count++] = json_text(s_exercises, node);
        }
        shuffle(s_chips, s_chip_count);
    } else {
        s_kind = MATCH;
        strcpy(s_prompt, "Relie chaque mot à sa traduction");
        s_pair_count = 0;
        json_node_t left = json_first(s_exercises, json_get(s_exercises, exercise, "l2"));
        json_node_t right = json_first(s_exercises, json_get(s_exercises, exercise, "l1"));
        for (; left && right && s_pair_count < MAX_PAIRS; left = json_next(s_exercises, left), right = json_next(s_exercises, right)) {
            s_pairs[s_pair_count] = s_pair_count;
            s_left[s_pair_count] = json_text(s_exercises, left);
            s_other[s_pair_count++] = json_text(s_exercises, right);
        }
        shuffle(s_pairs, s_pair_count);
        s_selected = s_flash = -1;
        s_linked = s_errors = 0;
    }
    show(SCREEN_QUIZ);
}

static void restart(void)
{
    shuffle(s_questions, s_question_count);
    s_question = s_score = 0;
    open_question();
}

void quiz_free(void)
{
    json_free(s_exercises);
    s_exercises = NULL;
}

bool quiz_start(void)
{
    static char path[160];
    quiz_free();
    snprintf(path, sizeof(path), "/exercises/%s.json", g_sheets[g_sheet].id);
    s_exercises = load_json(path, false, false);
    refresh();
    if (!s_exercises) return false;
    s_question_count = 0;
    const json_node_t list = json_get(s_exercises, json_root(s_exercises), "exercises");
    for (json_node_t node = json_first(s_exercises, list); node && s_question_count < MAX_QUESTIONS; node = json_next(s_exercises, node)) {
        if (can_play(node)) s_questions[s_question_count++] = node;
    }
    if (!s_question_count) return false;
    restart();
    return true;
}

/* ---- The end ---- */

static int asked(void) { return s_question_count < settings.questions ? s_question_count : settings.questions; }

static int percent(void) { return s_score * 100 / asked(); }

static void finish(void)
{
    sheet_t *sheet = &g_sheets[g_sheet];
    const int score = percent();
    s_before = sheet->best;
    s_record = score_record(sheet->id, score);
    if (s_record) sheet->best = score;
    s_days = streak_record();
    const char *level = score >= 100 ? "perfect" : score >= 90 ? "great" : score >= 70 ? "good" : score >= 50 ? "ok" : "retry";
    const json_node_t list = json_get(g_index, json_get(g_index, json_root(g_index), "cheers"), level);
    const json_node_t cheer = json_at(g_index, list, random_below(json_count(g_index, list)));
    s_cheer = json_text(g_index, json_get(g_index, cheer, "t"));
    s_cheer_translation = json_text(g_index, json_get(g_index, cheer, "n"));
    s_party_since = score >= 100 ? esp_timer_get_time() : 0;
    show(SCREEN_RESULT);
    if (s_party_since) call_later(1);
}

static void next_question(void)
{
    if (++s_question >= asked()) finish();
    else open_question();
}

static void answered(bool right)
{
    s_answered = true;
    s_score += right;
    s_mood = right ? &fox_happy_40 : &fox_sad_40;
    refresh();
    call_later(right ? AFTER_RIGHT_MS : AFTER_WRONG_MS);
}

/* ---- The screen of a question ---- */

static int prompt(int y)
{
    const int inner = g_width - 2 * MARGIN - 16;
    const font_t *font = s_kind != MATCH && ui_text_height(s_prompt, &font_large, inner) <= 2 * font_large.line_height ? &font_large : &font_small;
    const int height = ui_text_height(s_prompt, font, inner) + 10;
    ui_box(MARGIN, y, g_width - 2 * MARGIN, height, 10, COLOR_PROMPT, COLOR_PROMPT);
    ui_text(MARGIN + 8, y + 5, inner, s_prompt, font, UI_CENTER, 0xE8F4FD, UI_WHITE);
    return height;
}

static int choices(int y)
{
    const int width = g_width - 2 * MARGIN, half = (width - GAP) / 2;
    bool columns = s_choice_count > 2;
    for (int i = 0; i < s_choice_count; i++) columns = columns && ui_text_width(clean(s_choices[i]), &font_small) <= half - 16;
    for (int i = 0; i < s_choice_count; i++) {
        const uint32_t color = !s_answered ? COLOR_BUTTON : i == s_right ? COLOR_RIGHT : i == s_chosen ? COLOR_WRONG : COLOR_USED;
        const char *text = clean(s_choices[i]);
        if (columns) {
            const int height = button(MARGIN + (i % 2) * (half + GAP), y, half, text, color, NULL, DO_ANSWER, i);
            if (i % 2 || i + 1 == s_choice_count) y += height + GAP;
        } else {
            y += button(MARGIN, y, width, text, color, NULL, DO_ANSWER, i) + GAP;
        }
    }
    return y;
}

static bool is_sentence_right(void)
{
    for (int i = 0; i < s_word_count; i++) {
        if (strcmp(s_words[s_chips[s_picked[i]]], s_words[i]) != 0) return false;
    }
    return true;
}

static int order(int y)
{
    static char text[700];
    const int width = g_width - 2 * MARGIN;
    /* After a mistake, the right sentence */
    const bool correction = s_answered && !is_sentence_right();
    const int count = correction ? s_word_count : s_picked_count;
    text[0] = 0;
    for (int i = 0; i < count; i++) {
        const size_t used = strlen(text);
        snprintf(text + used, sizeof(text) - used, "%s%s", i ? " " : "", clean(s_words[correction ? i : s_chips[s_picked[i]]]));
    }
    const int text_height = ui_text_height(*text ? text : " ", &font_small, width - 16);
    ui_box(MARGIN, y, width, text_height + 10, 8, COLOR_CARD, COLOR_CARD);
    ui_text(MARGIN + 8, y + 5, width - 16, text, &font_small, UI_LEFT, !s_answered ? UI_WHITE : correction ? 0xEF5350 : 0x66BB6A, UI_WHITE);
    y += text_height + 10 + GAP;

    const int height = font_small.line_height + 12;
    int x = MARGIN;
    for (int i = 0; i < s_chip_count; i++) {
        const char *word = clean(s_words[s_chips[i]]);
        const int chip = ui_text_width(word, &font_small) + 18;
        bool used = false;
        for (int j = 0; j < s_picked_count; j++) used = used || s_picked[j] == i;
        if (x > MARGIN && x + chip > MARGIN + width) {
            x = MARGIN;
            y += height + GAP;
        }
        /* Its place stays empty, so that the others don't move */
        const uint32_t color = used ? COLOR_USED : COLOR_BUTTON;
        ui_box(x, y, chip, height, 8, used ? color : 0x4A5670, color);
        if (!used) ui_text(x + 9, y + 6, chip, word, &font_small, UI_LEFT, UI_WHITE, UI_WHITE);
        zone(x, y, chip, height, DO_CHIP, i);
        x += chip + GAP;
    }
    return y + height + GAP;
}

static int match(int y)
{
    const int half = (g_width - 2 * MARGIN - GAP) / 2;
    for (int i = 0; i < s_pair_count; i++) {
        const char *left = clean(s_left[i]), *right = clean(s_other[s_pairs[i]]);
        const int left_height = button_height(half, left, NULL), right_height = button_height(half, right, NULL);
        const uint32_t left_color = s_linked >> i & 1 ? COLOR_RIGHT : s_selected == i ? COLOR_SELECTED : COLOR_BUTTON;
        const uint32_t right_color = s_linked >> s_pairs[i] & 1 ? COLOR_RIGHT : s_flash == i ? COLOR_WRONG : COLOR_BUTTON;
        button(MARGIN, y, half, left, left_color, NULL, DO_LEFT, i);
        button(MARGIN + half + GAP, y, half, right, right_color, NULL, DO_RIGHT, i);
        y += (left_height > right_height ? left_height : right_height) + GAP;
    }
    return y;
}

void quiz_build(void)
{
    static char text[48];
    int y = MARGIN;
    y += prompt(y) + GAP;
    if (s_kind == ORDER) {
        const int height = 30;
        ui_text(MARGIN, y + 5, g_width - 60, s_hint, &font_small, UI_LEFT, COLOR_DIM, COLOR_DIM);
        ui_box(g_width - MARGIN - 44, y, 44, height, 8, COLOR_WARNING, COLOR_WARNING);
        ui_text(g_width - MARGIN - 44, y + 2, 44, "↻", &font_large, UI_CENTER, UI_WHITE, UI_WHITE);
        zone(g_width - MARGIN - 44, y, 44, height, DO_RESET, 0);
        y = order(y + height + GAP);
    } else {
        if (*s_hint) y += centered(y, clean(s_hint), &font_small, COLOR_DIM) + GAP;
        y = s_kind == MATCH ? match(y) : choices(y);
    }
    footer(y, NULL, false, false);
    snprintf(text, sizeof(text), "%d/%d", s_question + 1, asked());
    const int line = g_height - FOOTER + (FOOTER - font_small.line_height) / 2, right = g_width - MARGIN - s_mood->width;
    ui_text(56, line, 56, text, &font_small, UI_LEFT, UI_WHITE, UI_WHITE);
    snprintf(text, sizeof(text), "Score : %d", s_score);
    ui_text(right - 98, line, 94, text, &font_small, UI_LEFT, UI_WHITE, UI_WHITE);
    ui_image(right, g_height - s_mood->height, s_mood);
}

static void link_with(int row)
{
    const int pair = s_pairs[row];
    if (s_selected < 0 || s_linked >> pair & 1) return;
    if (pair != s_selected) {
        s_errors++;
        s_mood = &fox_sad_40;
        s_flash = row;
        call_later(FLASH_MS);
    } else {
        s_linked |= 1 << pair;
        s_selected = -1;
        s_mood = &fox_happy_40;
        if (s_linked == (1 << s_pair_count) - 1) answered(s_errors == 0);
    }
    refresh();
}

static void pick(int chip)
{
    for (int i = 0; i < s_picked_count; i++) {
        if (s_picked[i] == chip) return;
    }
    s_picked[s_picked_count++] = chip;
    if (s_picked_count == s_word_count) answered(is_sentence_right());
    refresh();
}

void quiz_action(int action, int argument)
{
    if (s_answered) {           /* no need to wait */
        if (action >= ACTION_SCREEN) next_question();
        return;
    }
    switch (action) {
        case DO_ANSWER:
            s_chosen = argument;
            answered(argument == s_right);
            break;
        case DO_CHIP: pick(argument); break;
        case DO_RESET:
            s_picked_count = 0;
            refresh();
            break;
        case DO_LEFT:
            if (s_linked >> argument & 1) break;
            s_selected = s_selected == argument ? -1 : argument;
            refresh();
            break;
        case DO_RIGHT: link_with(argument); break;
    }
}

void quiz_tick(void)
{
    if (s_answered) {
        next_question();
    } else if (s_flash >= 0) {
        s_flash = -1;
        refresh();
    }
}

/* ---- The result ---- */

static void confetti(void)
{
    static const uint32_t COLORS[] = { 0xFFD54F, 0xFF8A65, 0x81C784, 0x4FC3F7, 0xBA68C8, 0xF06292 };
    const int time = (int)((esp_timer_get_time() - s_party_since) / 1000);
    for (int i = 0; i < 28; i++) {
        const int wait = i * 397 % 900, fall = 1100 + i * 211 % 700;
        if (time < wait) continue;
        const int y = (time - wait) * (g_height + 12) / fall - 12;
        if (y < g_height) ui_box((i * 73 + 11) % (g_width - 8) + (time / 120 + i) % 5, y, 6, 9, 1, COLORS[i % 6], COLORS[i % 6]);
    }
}

void result_build(void)
{
    static char text[64];
    const int score = percent(), width = g_width - 2 * MARGIN, half = (width - GAP) / 2;
    int y = MARGIN;
    const bool two = score >= 70;
    const image_t *fox = score >= 50 ? &fox_happy_64 : &fox_sad_64;
    const int left = (g_width - fox->width - (two ? rabbit_happy_64.width + 6 : 0)) / 2;
    ui_image(left, y, fox);
    if (two) ui_image(left + fox->width + 6, y, &rabbit_happy_64);
    y += fox->height + 2;
    if (*s_cheer) y += centered(y, clean(s_cheer), &font_large, score >= 50 ? COLOR_ORANGE : COLOR_DIM);
    if (*s_cheer_translation) y += centered(y, clean(s_cheer_translation), &font_small, COLOR_DIM);
    if (s_record && s_before >= 0) snprintf(text, sizeof(text), "Score : %d / %d  \1Nouveau record !\2", s_score, asked());
    else if (s_before >= 0) snprintf(text, sizeof(text), "Score : %d / %d  \1Record : %d %%\2", s_score, asked(), s_before);
    else snprintf(text, sizeof(text), "Score : %d / %d", s_score, asked());
    y += ui_text(MARGIN, y, width, text, &font_small, UI_CENTER, UI_WHITE, COLOR_GOLD);
    if (s_days >= 2) {
        snprintf(text, sizeof(text), "%d jours de suite !", s_days);
        y += centered(y, text, &font_small, COLOR_ORANGE);
    }
    y += GAP;
    const bool next = g_sheet + 1 < g_sheet_count;
    button(MARGIN, y, next ? half : width, "Rejouer", COLOR_EXERCISES, NULL, DO_AGAIN, 0);
    if (next) button(MARGIN + half + GAP, y, half, "Fiche suivante", COLOR_READ, NULL, DO_NEXT_SHEET, 0);
    y += button_height(half, "Fiche suivante", NULL) + GAP;
    footer(y, NULL, false, false);
    if (s_party_since) confetti();
}

void result_action(int action, int argument)
{
    if (action == DO_AGAIN) {
        restart();
    } else if (action == DO_NEXT_SHEET || (action == ACTION_NEXT && g_sheet + 1 < g_sheet_count)) {
        quiz_free();
        g_sheet++;
        g_group = g_sheets[g_sheet].group;
        show(SCREEN_SHEET);
    }
}

void result_tick(void)
{
    if (esp_timer_get_time() - s_party_since > 2800000) s_party_since = 0;
    refresh();
    if (s_party_since) call_later(30);
}
