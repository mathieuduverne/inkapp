/*
 * settings.h - what the owner chose on the Settings page of the inkapp list
 * (apps/launcher), for every app to follow (docs/settings.md).
 *
 * ADDS/inkapp/data/settings.txt, one "key value" per line. A start script
 * gives its path with --settings. Without the file, or for a key that is not
 * there, the first value of the list holds; for the language, English. Apps have versions of their own,
 * so a line that a program does not know stays as it is.
 */
#ifndef MB_UTIL_SETTINGS_H
#define MB_UTIL_SETTINGS_H

#include "util.h"

typedef enum { SET_LANG, SET_LANG_MATHLAB, SET_LANG_WRITING, SET_PAPER, SET_FINGER, SET_SHAPES, SET_CLEANING, SETTING_COUNT } SettingId;

/* The values, in the order of SETTING_VALUES (settings.c). */
enum { LANG_SAME, LANG_ENGLISH, LANG_FRENCH }; /* SAME: as the Kobo, as inkapp, as the app */
enum { PAPER_DOTS, PAPER_SQUARES, PAPER_LINES, PAPER_BLANK };
enum { FINGER_WRITES, FINGER_NEVER }; /* writes until a stylus is used */
enum { SHAPES_ON, SHAPES_OFF };       /* a drawn shape snaps when the pen rests */
enum { CLEANING_NORMAL, CLEANING_OFTEN, CLEANING_RARELY };

#define SETTING_VALUES_MAX 4
extern const char *const SETTING_VALUES[SETTING_COUNT][SETTING_VALUES_MAX]; /* NULL after the last */

typedef struct {
	char       *path; /* NULL: nothing is saved */
	int         v[SETTING_COUNT];
	bool        lang_saved; /* the language was in the file */
	const char *kobo; /* the language of the Kobo itself, "en" or "fr" */
} Settings;

void settings_load(Settings *s, const char *path);
void settings_free(Settings *s);
/* Changes one and saves it at once. */
void settings_set(Settings *s, SettingId id, int value);
void settings_reset(Settings *s);

/* "en" or "fr". `same` is what LANG_SAME stands for; NULL: the language of the Kobo.
 *   lang    = settings_lang(s, SET_LANG, NULL)
 *   writing = settings_lang(s, SET_LANG_WRITING, lang) */
const char *settings_lang(const Settings *s, SettingId id, const char *same);
/* How many screens or moves between two cleaning flashes, from the usual number. */
int settings_cleaning(const Settings *s, int usual);

#endif
