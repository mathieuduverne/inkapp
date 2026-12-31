/*
 * kit.h - the shortest way to an app. The kit opens the screen, the pen, the
 * fonts and the owner's settings, runs the loop, and gives everything back to
 * the Kobo. The app says what to draw and what a tap does:
 *
 *   static void draw(Kit *k) { kit_header(k, "Hello"); ui_button(&k->ui, 1, ...); }
 *   static void tap(Kit *k, int id) { ... }
 *
 *   int main(int argc, char **argv)
 *   {
 *       return kit_run(argc, argv, &(KitApp) { .name = "hello", .draw = draw, .tap = tap });
 *   }
 *
 * The whole screen is drawn again after each tap, and only what changed is
 * sent to the panel. docs/your-app.md is the guide, examples/ has two apps.
 * An app that needs its own loop uses platform/screen.h instead.
 */
#ifndef MB_KIT_H
#define MB_KIT_H

#include "../gfx/font.h"
#include "../paper/paper.h"
#include "../platform/screen.h"
#include "../ui/ui.h"
#include "../util/settings.h"
#include "../util/util.h"

typedef struct Kit Kit;

/* Everything but name and draw may be left out. */
typedef struct {
	const char *name; /* the id of the app: names its log */
	void       *state;                       /* the app's own data, as k->state */
	bool        paper;                       /* wants k->paper: the pens, eraser, lasso and pages of the core */
	void (*open)(Kit *k);                    /* once, before the first picture: load what was saved */
	void (*draw)(Kit *k);                    /* draw everything, on a white screen */
	void (*tap)(Kit *k, int id);             /* something given to ui_button or ui_hit was tapped */
	void (*page)(Kit *k, int step);          /* a page-turn button: 1 or -1 */
	void (*rest)(Kit *k);                    /* the writing changed, and the pen has rested for a moment */
	void (*job)(Kit *k, int result);         /* the job of platform_job_start is done */
	void (*save)(Kit *k);                    /* the app closes, or the Kobo goes to sleep */
} KitApp;

struct Kit {
	const KitApp *app;
	void         *state;
	Canvas       *c; /* draw here */
	UI            ui;
	const char   *lang; /* "en" or "fr" */
	const char   *data; /* the folder of what the app saves; updates never touch it */
	Settings      settings;
	Screen        screen;
	Paper         paper; /* with .paper: set paper.area in draw, then paper_draw */
	bool          quit;
	/* the kit's own */
	bool     changed, unsaved;
	int      inkpage, pages;
	uint32_t since;
};

/* An app keeps its ids from 1 to 8000. */
enum { ID_KIT_CLOSE = 8999 };

int  kit_run(int argc, char **argv, const KitApp *app); /* returns what main returns */
void kit_quit(Kit *k);
/* The title at the top and the button that closes the app. Returns the y under it. */
int  kit_header(Kit *k, const char *title);
/* A new page: the next picture comes with the flash that wipes old traces, now and then. */
void kit_new_page(Kit *k);
/* The writing on the paper, read on the Kobo by the networks of the package
 * "handwriting": text (one line per line of writing) or a formula in LaTeX.
 * To be freed; "" when there is nothing to read. */
char *kit_read_text(Kit *k);
char *kit_read_formula(Kit *k);

#endif
