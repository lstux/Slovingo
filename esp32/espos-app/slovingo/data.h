/*
 * The courses (downloaded, and kept on the SD card or in the flash) and what is remembered of the player:
 * settings, scores, days in a row.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "eos_http.h"

typedef struct {
    char site[128];             /* where courses.json is, with a / at the end */
    char course[128];           /* the "api/" folder of the course, from the site or complete. Empty: not chosen yet */
    char name[32];              /* of the player */
    int questions;              /* in a series of exercises */
    int cache_hours;            /* before a file is downloaded again */
} settings_t;

extern settings_t settings;

void data_init(void);
void data_end(void);
void settings_save(void);

typedef enum { DATA_OK, DATA_CANCELLED, DATA_NO_NETWORK, DATA_MISSING, DATA_NO_MEMORY } data_result_t;

/**
 * Reads a file of the site ("courses.json"), or of the course when @a path starts with a '/' ("/index.json").
 * An old copy is used when the network doesn't answer.
 *
 * @param refresh downloads again, even when there is a recent copy
 * @param[out] data to free(), with a zero after the end
 */
data_result_t data_load(const char *path, bool refresh, eos_http_progress_t progress, char **data, size_t *size);
/** Is there a copy that data_load() would use without the network? */
bool data_is_kept(const char *path);
/** Forgets the copies. Scores and settings stay. */
void data_clear(void);

/** The best score of a sheet of this course in percent, -1 when its exercises were never done */
int score_best(const char *sheet);
/** @return true when it is better than before */
bool score_record(const char *sheet, int percent);

/** Counts today. @return the number of days in a row, 0 when the date is not known */
int streak_record(void);
