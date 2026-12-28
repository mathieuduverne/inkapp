/* settings_page.h - the Settings of inkapp, one row per choice (docs/settings.md). */
#ifndef MB_SETTINGS_PAGE_H
#define MB_SETTINGS_PAGE_H

#include "ui/ui.h"
#include "util/settings.h"

/* Tap targets from here on belong to the page. */
enum { ID_SETTINGS_BACK = 1000, ID_SETTINGS_RESET, ID_SETTINGS_ROW };

typedef struct {
	Settings *set;
	bool      fr;
	bool      mathlab; /* installed: its language has a row */
	bool      debug;   /* the switch as it is now, kept by the launcher */
} SettingsPage;

void settings_page_draw(UI *ui, const SettingsPage *p);
/* Changes what was tapped; false if it was something else. */
bool settings_page_tap(SettingsPage *p, int id);

#endif
