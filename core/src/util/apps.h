/*
 * apps.h - what is installed on the Kobo. Everything of inkapp comes in
 * packages, each with its own version: inkapp itself (the list, Sync, the
 * fonts) and one per app. A package has a folder:
 *
 *   ADDS/inkapp/       inkapp itself, id "inkapp"
 *   ADDS/mathlab/      Math Lab, where it has always been
 *   ADDS/inkapp/ID/    any other
 *
 * with version.txt ("v0.4.0"), app.txt (KEY=VALUE lines: name, icon, about;
 * name-fr, about-fr; core, the inkapp it needs; with, what it works better
 * with) and, when there is something to start, ID.sh. What the app
 * saves is in data/, which no update touches. apps/sync/helper/packages.go
 * knows the same rules.
 */
#ifndef MB_UTIL_APPS_H
#define MB_UTIL_APPS_H

#include "util.h"

#define MAX_APPS 24

typedef struct {
	char  id[32];
	char *text;        /* app.txt, "" if there is none */
	char  version[64]; /* "" if not known */
	bool  installed, starts;
} App;

char *app_folder(const char *adds, const char *id);
/* Reads one package; false (and id only) if it is not installed. */
bool app_read(App *a, const char *adds, const char *id);
/* Every installed package but inkapp itself, Math Lab first, then by id. */
int  apps_list(const char *adds, App out[MAX_APPS]);
void app_free(App *a);
/* A line KEY=VALUE of such a text, or NULL. app_value_in: KEY-fr first, in French. */
char *app_value(const char *text, const char *key);
char *app_value_in(const char *text, const char *key, bool fr);
/* Versions "v1.2.3": < 0, 0 or > 0. Anything else counts as older than all. */
int version_compare(const char *a, const char *b);

#endif
