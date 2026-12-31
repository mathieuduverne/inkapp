/* settings.c - see settings.h. */
#include "settings.h"

#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const KEYS[SETTING_COUNT] = { "lang", "lang-mathlab", "lang-writing", "paper", "finger", "shapes", "cleaning" };

const char *const SETTING_VALUES[SETTING_COUNT][SETTING_VALUES_MAX] = {
	[SET_LANG]         = { "auto", "en", "fr" },
	[SET_LANG_MATHLAB] = { "auto", "en", "fr" },
	[SET_LANG_WRITING] = { "auto", "en", "fr" },
	[SET_PAPER]        = { "dots", "squares", "lines", "blank" },
	[SET_FINGER]       = { "writes", "never" },
	[SET_SHAPES]       = { "on", "off" },
	[SET_CLEANING]     = { "normal", "often", "rarely" },
};

/* A file `up` folders above that of the settings. Without "..", which needs a
 * folder that may not be there yet. */
static char *above(const char *path, int up, const char *rest)
{
	char *copy = xstrdup(path), *dir = dirname(copy);
	while (up--) dir = dirname(dir);
	char *p = path_join(dir, rest);
	free(copy);
	return p;
}

/* Until version 0.4 the only setting was the language, in Math Lab's folder. */
static char *read_text(const char *path)
{
	char *txt = file_read_all(path, NULL);
	if (txt) return txt;
	char *before = above(path, 2, "mathlab/data/settings.txt");
	txt          = file_read_all(before, NULL);
	free(before);
	return txt;
}

/* The key a line is about, or -1. */
static int key_of(const char *line)
{
	size_t n = strcspn(line, " ");
	for (int i = 0; i < SETTING_COUNT; i++)
		if (strlen(KEYS[i]) == n && !strncmp(line, KEYS[i], n)) return i;
	return -1;
}

void settings_load(Settings *s, const char *path)
{
	*s = (Settings) { .path = path ? xstrdup(path) : NULL, .kobo = "en", .v[SET_LANG] = LANG_ENGLISH };
	if (!path) return;
	char *txt = read_text(path), *save = NULL;
	for (char *l = txt ? strtok_r(txt, "\r\n", &save) : NULL; l; l = strtok_r(NULL, "\r\n", &save)) {
		int   k     = key_of(l);
		char *value = strchr(l, ' ');
		for (int i = 0; k >= 0 && value && i < SETTING_VALUES_MAX && SETTING_VALUES[k][i]; i++)
			if (!strcmp(SETTING_VALUES[k][i], value + 1)) s->v[k] = i, s->lang_saved |= k == SET_LANG;
	}
	free(txt);
	char *conf = above(path, 3, ".kobo/Kobo/Kobo eReader.conf"), *locale = conf_value(conf, "ApplicationPreferences", "CurrentLocale");
	if (locale && str_starts_with(locale, "fr")) s->kobo = "fr";
	free(locale);
	free(conf);
}

void settings_free(Settings *s)
{
	free(s->path);
	s->path = NULL;
}

static void save(const Settings *s, const char *txt)
{
	char *copy = xstrdup(s->path);
	dir_ensure(dirname(copy));
	if (!file_write_atomic(s->path, txt, strlen(txt))) LOG_WARN("cannot write %s", s->path);
	free(copy);
}

void settings_set(Settings *s, SettingId id, int value)
{
	s->v[id] = value;
	s->lang_saved |= id == SET_LANG;
	LOG_INFO("setting %s %s", KEYS[id], SETTING_VALUES[id][value]);
	if (!s->path) return;
	StrBuf out = { 0 };
	char  *txt = read_text(s->path), *at = NULL;
	for (char *l = txt ? strtok_r(txt, "\r\n", &at) : NULL; l; l = strtok_r(NULL, "\r\n", &at))
		if (key_of(l) != (int) id) sb_appendf(&out, "%s\n", l);
	sb_appendf(&out, "%s %s\n", KEYS[id], SETTING_VALUES[id][value]);
	save(s, out.data);
	free(txt);
	sb_free(&out);
}

void settings_reset(Settings *s)
{
	memset(s->v, 0, sizeof s->v);
	s->v[SET_LANG] = LANG_ENGLISH;
	LOG_INFO("settings reset");
	if (s->path) save(s, "lang en\n"); /* written, for the apps older than this rule */
}

const char *settings_lang(const Settings *s, SettingId id, const char *same)
{
	return s->v[id] != LANG_SAME ? SETTING_VALUES[id][s->v[id]] : same ? same : s->kobo;
}

int settings_cleaning(const Settings *s, int usual)
{
	return s->v[SET_CLEANING] == CLEANING_OFTEN ? MB_MAX(1, usual / 2) : s->v[SET_CLEANING] == CLEANING_RARELY ? usual * 4 : usual;
}
