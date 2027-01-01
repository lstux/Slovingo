/*
 * The written exercises of a sheet: multiple choice, missing word, words to put in order, words to pair. The
 * "listen" ones wait for the sound. A series of ten at most, in a random order.
 */
#include "slv.h"

#include "esp_random.h"

#define SERIES 10
#define MOST 60             /* exercises of a sheet */
#define CHOICES 4
#define PAIRS 6
#define WORDS 16

static cJSON *s_document;
static const cJSON *s_list[MOST];
static int s_count, s_at, s_right;
static char s_title[96];
static lv_event_cb_t s_back;
static lv_timer_t *s_next;
static bool s_answered;

/* Of the question shown */
static char s_answer[SLV_TEXT];                     /* what is expected */
static char s_words[WORDS][64];
static int s_word_count, s_chosen[WORDS], s_chosen_count, s_expected;
static lv_obj_t *s_word_buttons[WORDS];
static lv_obj_t *s_built, *s_buttons[2 * PAIRS], *s_feedback, *s_fox;
static int s_pair_of[2 * PAIRS], s_picked, s_left_to_pair, s_mistakes;

static void ask(void);
static void result(void);

static bool playable(const cJSON *e)
{
    const char *type = slv_str(e, "type");
    return !strcmp(type, "qcm") || !strcmp(type, "fill-blank") || !strcmp(type, "order") || !strcmp(type, "match");
}

int slv_quiz_count(const cJSON *exercises)
{
    int n = 0;
    const cJSON *list = cJSON_GetObjectItem(exercises, "exercises");
    for (int i = 0; i < cJSON_GetArraySize(list); i++) n += playable(cJSON_GetArrayItem(list, i));
    return n;
}

static void shuffle(int *values, int count)
{
    for (int i = count - 1; i > 0; i--) {
        const int j = esp_random() % (i + 1), keep = values[i];
        values[i] = values[j];
        values[j] = keep;
    }
}

static void next(lv_timer_t *timer)
{
    lv_timer_delete(s_next);
    s_next = NULL;
    if (++s_at < s_count) ask();
    else result();
}

/* Counts the answer, then goes on by itself: later after a mistake, to leave time to read */
static void answered(bool right, const char *expected)
{
    s_answered = true;
    s_right += right;
    static char text[SLV_TEXT + 16];       /* static: the display task has little stack */
    snprintf(text, sizeof(text), right ? "Bravo !" : "La réponse : %s", expected);
    lv_label_set_text(s_feedback, text);
    lv_obj_set_style_text_color(s_feedback, right ? SLV_GREEN : SLV_RED, 0);
    lv_image_set_src(s_fox, right ? &slv_fox_happy : &slv_fox_sad);
    s_next = lv_timer_create(next, right ? 900 : 2800, NULL);
}

/* ---- Choices: multiple choice and missing word ---- */

static void chosen(lv_event_t *event)
{
    if (s_answered) return;
    lv_obj_t *button = lv_event_get_target_obj(event);
    const bool right = (intptr_t)lv_event_get_user_data(event) == 1;
    for (int i = 0; i < CHOICES; i++) {
        if (s_buttons[i] && lv_obj_get_child_count(s_buttons[i]) && strcmp(lv_label_get_text(lv_obj_get_child(s_buttons[i], 0)), s_answer) == 0) {
            lv_obj_set_style_bg_color(s_buttons[i], SLV_GREEN, 0);
        }
    }
    if (!right) lv_obj_set_style_bg_color(button, SLV_RED, 0);
    answered(right, s_answer);
}

static void choices(lv_obj_t *body, const char *right, const cJSON *others)
{
    slv_clean(right, s_answer, sizeof(s_answer));
    char text[CHOICES][128];
    int count = 1, order[CHOICES];
    snprintf(text[0], sizeof(text[0]), "%.127s", s_answer);
    for (int i = 0; i < cJSON_GetArraySize(others) && count < CHOICES; i++) {
        const char *other = cJSON_GetStringValue(cJSON_GetArrayItem(others, i));
        if (other) slv_clean(other, text[count++], sizeof(text[0]));
    }
    for (int i = 0; i < count; i++) order[i] = i;
    shuffle(order, count);
    lv_obj_t *row = slv_row(body);
    for (int i = 0; i < count; i++) s_buttons[i] = slv_button(row, text[order[i]], (slv_width() - SLV_GAP) / 2, chosen, order[i] == 0);
}

/* ---- Words in order ---- */

static void show_built(void)
{
    static char text[SLV_TEXT];
    text[0] = 0;
    for (int i = 0; i < s_chosen_count; i++) {
        const size_t at = strlen(text);
        snprintf(text + at, sizeof(text) - at, "%s%s", i ? " " : "", s_words[s_chosen[i]]);
    }
    lv_label_set_text(s_built, s_chosen_count ? text : "...");
}

static void word_chosen(lv_event_t *event)
{
    if (s_answered || s_chosen_count >= s_expected) return;
    const int i = (intptr_t)lv_event_get_user_data(event);
    s_chosen[s_chosen_count++] = i;
    lv_obj_set_hidden(lv_event_get_target_obj(event), true);
    show_built();
    if (s_chosen_count < s_expected) return;
    answered(strcmp(lv_label_get_text(s_built), s_answer) == 0, s_answer);
}

static void erase(lv_event_t *event)
{
    if (s_answered || !s_chosen_count) return;
    lv_obj_set_hidden(s_word_buttons[s_chosen[--s_chosen_count]], false);
    show_built();
}

/* Adds the words of @a text to s_words, those already there left out if @a only_new */
static void split(const char *text, bool only_new)
{
    static char clean[SLV_TEXT];
    slv_clean(text, clean, sizeof(clean));
    for (char *word = clean; *word && s_word_count < WORDS;) {
        char *end = strchr(word, ' ');
        if (end) *end = 0;
        int i = 0;
        while (i < s_word_count && strcmp(s_words[i], word) != 0) i++;
        if (*word && (!only_new || i == s_word_count)) snprintf(s_words[s_word_count++], sizeof(s_words[0]), "%.63s", word);
        if (!end) break;
        word = end + 1;
    }
}

static void order(lv_obj_t *body, const cJSON *e)
{
    /* The words of the sentence, plus those of the chunks that are not in it */
    s_word_count = s_chosen_count = 0;
    split(slv_str(e, "l2"), false);
    s_expected = s_word_count;
    s_answer[0] = 0;
    for (int i = 0; i < s_expected; i++) {
        const size_t at = strlen(s_answer);
        snprintf(s_answer + at, sizeof(s_answer) - at, "%s%.63s", i ? " " : "", s_words[i]);
    }
    const cJSON *tokens = cJSON_GetObjectItem(e, "tokens_l2");
    for (int i = 0; i < cJSON_GetArraySize(tokens); i++) {
        const char *token = cJSON_GetStringValue(cJSON_GetArrayItem(tokens, i));
        if (token && !strstr(s_answer, token)) split(token, true);
    }
    int order[WORDS];
    for (int i = 0; i < s_word_count; i++) order[i] = i;
    shuffle(order, s_word_count);

    lv_obj_t *panel = slv_panel(body, SLV_PANEL);
    s_built = slv_label(panel, "...", &slv_font_title, lv_color_white());
    lv_obj_set_width(s_built, lv_pct(100));
    lv_obj_t *row = slv_row(body);
    for (int k = 0; k < s_word_count; k++) s_word_buttons[order[k]] = slv_button(row, s_words[order[k]], 0, word_chosen, order[k]);
    slv_button(body, "Effacer le dernier mot", 0, erase, 0);
}

/* ---- Pairs ---- */

static void paired(lv_event_t *event)
{
    if (s_answered) return;
    const int i = (intptr_t)lv_event_get_user_data(event);
    const int side = i & 1;
    if (s_picked < 0 || (s_picked & 1) == side) {
        if (s_picked >= 0) lv_obj_set_style_bg_color(s_buttons[s_picked], SLV_CARD, 0);
        s_picked = i;
        lv_obj_set_style_bg_color(s_buttons[i], lv_color_hex(0x3d6a8f), 0);
        return;
    }
    if (s_pair_of[i] == s_pair_of[s_picked]) {
        lv_obj_set_style_bg_color(s_buttons[i], SLV_GREEN, 0);
        lv_obj_set_style_bg_color(s_buttons[s_picked], SLV_GREEN, 0);
        lv_obj_set_clickable(s_buttons[i], false);
        lv_obj_set_clickable(s_buttons[s_picked], false);
        if (--s_left_to_pair == 0) answered(s_mistakes == 0, "tout est relié, avec une erreur");
    } else {
        lv_obj_set_style_bg_color(s_buttons[s_picked], SLV_CARD, 0);
        s_mistakes++;
        lv_label_set_text(s_feedback, "Non, essaie encore");
        lv_obj_set_style_text_color(s_feedback, SLV_RED, 0);
    }
    s_picked = -1;
}

static void match(lv_obj_t *body, const cJSON *e)
{
    const cJSON *l1 = cJSON_GetObjectItem(e, "l1"), *l2 = cJSON_GetObjectItem(e, "l2");
    int count = cJSON_GetArraySize(l1), left[PAIRS], right[PAIRS];
    if (count > cJSON_GetArraySize(l2)) count = cJSON_GetArraySize(l2);
    if (count > PAIRS) count = PAIRS;
    for (int i = 0; i < count; i++) left[i] = right[i] = i;
    shuffle(left, count);
    shuffle(right, count);
    s_picked = -1;
    s_mistakes = 0;
    s_left_to_pair = count;
    lv_obj_t *row = slv_row(body);
    for (int i = 0; i < 2 * count; i++) {
        const int side = i & 1, pair = side ? right[i / 2] : left[i / 2];
        const char *word = cJSON_GetStringValue(cJSON_GetArrayItem(side ? l1 : l2, pair));
        char text[128];
        slv_clean(word ? word : "", text, sizeof(text));
        s_pair_of[i] = pair;
        s_buttons[i] = slv_button(row, text, (slv_width() - SLV_GAP) / 2, paired, i);
    }
}

/* ---- The series ---- */

static void ask(void)
{
    const cJSON *e = s_list[s_at];
    const char *type = slv_str(e, "type");
    static char prompt[SLV_TEXT], raw[SLV_TEXT], translation[SLV_TEXT];
    char title[160];
    snprintf(title, sizeof(title), "Question %d / %d  •  %d juste%s", s_at + 1, s_count, s_right, s_right > 1 ? "s" : "");
    lv_obj_t *body = slv_page(title, s_back);
    s_answered = false;
    memset(s_buttons, 0, sizeof(s_buttons));

    const char *hint = "Choisis la traduction";
    const bool to_target = esp_random() & 1;
    if (!strcmp(type, "qcm")) {
        slv_clean(slv_str(e, to_target ? "l1" : "l2"), prompt, sizeof(prompt));
    } else if (!strcmp(type, "fill-blank")) {
        hint = "Complète la phrase";
        const char *sentence = slv_str(e, "l2"), *missing = slv_str(e, "missing_l2");
        const char *at = *missing ? strstr(sentence, missing) : NULL;
        if (at) snprintf(raw, sizeof(raw), "%.*s____%s", (int)(at - sentence), sentence, at + strlen(missing));
        else snprintf(raw, sizeof(raw), "%s ____", sentence);
        slv_clean(raw, prompt, sizeof(prompt));
    } else if (!strcmp(type, "order")) {
        hint = "Remets les mots dans l'ordre";
        slv_clean(slv_str(e, "l1"), prompt, sizeof(prompt));
    } else {
        hint = "Relie chaque mot à sa traduction";
        prompt[0] = 0;
    }
    slv_bar(body, slv_width(), 14, s_at, s_count, lv_color_hex(0xffc93c));
    slv_label(body, hint, &slv_font_text, SLV_MUTED);
    if (prompt[0]) {
        lv_obj_t *label = slv_label(body, prompt, &slv_font_big, lv_color_white());
        lv_obj_set_width(label, lv_pct(100));
    }
    if (!strcmp(type, "fill-blank") && *slv_str(e, "l1")) {
        slv_clean(slv_str(e, "l1"), translation, sizeof(translation));
        slv_label(body, translation, &slv_font_text, SLV_MUTED);
    }

    if (!strcmp(type, "qcm")) {
        choices(body, slv_str(e, to_target ? "l2" : "l1"), cJSON_GetObjectItem(e, to_target ? "choices_l2" : "choices_l1"));
    } else if (!strcmp(type, "fill-blank")) {
        choices(body, slv_str(e, "missing_l2"), cJSON_GetObjectItem(e, "choices_l2"));
    } else if (!strcmp(type, "order")) {
        order(body, e);
    } else {
        match(body, e);
    }
    lv_obj_t *foot = slv_row(body);
    s_fox = slv_image(foot, &slv_fox_think);
    s_feedback = slv_label(foot, "", &slv_font_title, SLV_GREEN);
    lv_obj_set_width(s_feedback, slv_width() - 150);
}

static void again(lv_event_t *event);
static void to_next_sheet(lv_event_t *event) { slv_next_sheet(); }

/* A phrase of the course for the score, as on the web */
static const cJSON *cheer(int percent)
{
    const char *tier = percent == 100 ? "perfect" : percent >= 90 ? "great" : percent >= 70 ? "good" : percent >= SLV_DONE ? "ok" : "retry";
    const cJSON *list = cJSON_GetObjectItem(slv_cheers(), tier);
    const int n = cJSON_GetArraySize(list);
    return n ? cJSON_GetArrayItem(list, esp_random() % n) : NULL;
}

static void result(void)
{
    const int percent = s_right * 100 / s_count;
    const bool record = slv_record(slv_sheet_id(), percent);
    lv_obj_t *body = slv_page(s_title, s_back);
    lv_obj_t *faces = slv_row(body);
    lv_obj_set_flex_align(faces, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    slv_image(faces, percent >= 70 ? &slv_fox_happy : percent >= SLV_DONE ? &slv_fox_think : &slv_fox_sad);
    static char text[200];
    snprintf(text, sizeof(text), "%d / %d", s_right, s_count);
    slv_label(faces, text, &slv_font_big, percent >= SLV_DONE ? SLV_GREEN : SLV_RED);
    if (percent >= 70) slv_image(faces, &slv_rabbit);

    const cJSON *words = cheer(percent);
    lv_obj_t *panel = slv_panel(body, SLV_PANEL);
    if (words) {
        slv_clean(slv_str(words, "t"), text, sizeof(text));
        slv_label(panel, text, &slv_font_title, lv_color_white());
        slv_clean(slv_str(words, "n"), text, sizeof(text));
        slv_label(panel, text, &slv_font_text, SLV_MUTED);
    }
    if (record) slv_label(panel, "Nouveau record !", &slv_font_title, lv_color_hex(0xffc93c));
    const int days = slv_streak();
    if (days > 1) {
        snprintf(text, sizeof(text), "%d jours de suite !", days);
        slv_label(panel, text, &slv_font_text, lv_color_white());
    }
    lv_obj_t *row = slv_row(body);
    slv_button(row, "Recommencer", (slv_width() - SLV_GAP) / 2, again, 0);
    if (slv_has_next_sheet()) slv_button(row, "Fiche suivante", (slv_width() - SLV_GAP) / 2, to_next_sheet, 0);
}

static void start(void)
{
    const cJSON *list = cJSON_GetObjectItem(s_document, "exercises");
    int order[MOST], n = 0;
    for (int i = 0; i < cJSON_GetArraySize(list) && n < MOST; i++) {
        if (playable(cJSON_GetArrayItem(list, i))) order[n++] = i;
    }
    shuffle(order, n);
    s_count = n < SERIES ? n : SERIES;
    for (int i = 0; i < s_count; i++) s_list[i] = cJSON_GetArrayItem(list, order[i]);
    s_at = s_right = 0;
    if (s_count) ask();
}

static void again(lv_event_t *event) { start(); }

void slv_quiz_start(cJSON *document, const char *title, lv_event_cb_t back)
{
    slv_quiz_end();
    s_document = document;
    s_back = back;
    snprintf(s_title, sizeof(s_title), "%s", title);
    start();
}

void slv_quiz_end(void)
{
    if (s_next) lv_timer_delete(s_next);
    s_next = NULL;
    cJSON_Delete(s_document);
    s_document = NULL;
}
