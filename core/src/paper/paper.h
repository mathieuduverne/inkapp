/*
 * paper.h - paper to write on, with the tools of the Kobo Advanced Notebook
 * (paper.c says which). An app gives it a place on its screen, draws it with
 * the rest, and hands it the events:
 *
 *   paper_init(&p, &screen, &ui, "data/notebook.txt", refresh, app);
 *   paper_open(&p, ink);                    a drawing, which stays the app's
 *
 *   in the function that draws the screen:
 *     p.area = ...;                         where the writing is, all of it
 *     paper_draw(&p, visible);              the part that shows
 *     paper_draw_tools(&p, x, y, size), paper_draw_pages(&p, x, y, size)
 *     paper_draw_overlay(&p);               last: menus and the selection
 *
 *   in the loop:
 *     if (!io_wait_event(&ev, paper_timeout(&p))) paper_idle(&p);
 *     else if (!paper_event(&p, &ev)) ...   the event is for the app
 *     and paper_tap(&p, id) for a tap on one of the ids below
 *
 * Whenever something of the drawing changes, ink->dirty is set.
 */
#ifndef MB_PAPER_H
#define MB_PAPER_H

#include "../ink/ink.h"
#include "../platform/screen.h"
#include "../recog/recog.h"
#include "../ui/ui.h"
#include "../util/settings.h"

/* Tap targets of the paper: an app keeps its own below 9000. */
enum {
	ID_TOOL_PEN = 9000, ID_TOOL_LASSO, ID_TOOL_ERASER, ID_UNDO, ID_REDO, ID_MENU_BG, ID_ERASE_STROKE, ID_ERASE_PRECISE, ID_CLEAR,
	ID_SEL_DELETE, ID_SEL_DONE, ID_SEL_FORMULA, ID_SEL_TEXT, ID_PAGE_PREV, ID_PAGE_NEXT, ID_PAGE_ADD,
	ID_PEN_TYPE_BASE  = 9100, /* + InkPen */
	ID_PEN_SIZE_BASE  = 9110, /* + size index */
	ID_PEN_COLOR_BASE = 9120, /* + colour index */
};

typedef enum { PAPER_PEN, PAPER_LASSO, PAPER_ERASER } PaperTool;
typedef enum { ERASE_STROKE, ERASE_PRECISE } EraseMode;
typedef enum { MENU_NONE, MENU_PEN, MENU_ERASER } PaperMenu;

#define PEN_SIZE_COUNT 5

/* Kept between drawings and sessions. */
typedef struct {
	int tool;       /* PaperTool */
	int pen;        /* InkPen chosen in the pen menu */
	int size[5];    /* size index for each InkPen */
	int color;      /* of the writing pens (0..9) */
	int hl_color;   /* of the highlighter (0..4) */
	int erase_mode; /* EraseMode */
} PaperSettings;

typedef struct {
	Screen       *s;
	UI           *ui;
	void        (*refresh)(void *host, RefreshMode mode); /* draw the screen and send what changed */
	void         *host;
	char         *file; /* of the settings */
	PaperSettings set;
	bool          fr;
	bool          stylus_seen; /* then fingers no longer write */
	int           background;  /* PAPER_DOTS... (util/settings.h) */
	bool          no_shapes;   /* a stroke stays as it was drawn */

	InkDoc *ink;
	Rect    area, visible;
	Canvas *layer;       /* the paper and the ink of the page, under what the app draws */
	bool    layer_valid;
	PaperMenu menu;

	/* the gesture in progress */
	bool     drawing, erasing, lassoing, swiping, finger_pending;
	int      erase_mode;
	bool     shaped;                       /* the stroke snapped to a shape */
	int      hold_x, hold_y;               /* where the pen rests (shape recognition) */
	uint32_t hold_since;
	int      last_x, last_y;
	int      swipe_x, swipe_y;
	uint32_t tap_ms;                       /* the last tap of a finger, for a double-tap */
	int      tap_x, tap_y;
	Rect     ink_dirty;
	uint32_t last_flush;
	/* lasso */
	InkPoint *loop;
	int       nloop, loop_cap;
	int      *sel, nsel;
	bool      reading;                     /* turning them into text, which takes seconds */
	Rect      sel_box;
	int       drag;                        /* 0 none, 1 move, 2 resize */
	int       drag_x, drag_y;
	Rect      drag_shown;
} Paper;

void paper_init(Paper *p, Screen *s, UI *ui, char *settings_file, void (*refresh)(void *host, RefreshMode mode), void *host);
void paper_free(Paper *p);
void paper_set_language(Paper *p, const char *code); /* "fr", or English */
void paper_follow(Paper *p, const Settings *s);      /* background, finger, shapes */
void paper_open(Paper *p, InkDoc *ink);              /* NULL for none */

/* What is written on the page with the pens, in order: for the recognisers. */
RStroke *paper_writing(const Paper *p, int *n);
void     paper_writing_free(RStroke *s, int n);

void paper_draw(Paper *p, Rect visible);
int  paper_draw_tools(Paper *p, int x, int y, int size); /* five buttons; returns the next x */
int  paper_draw_pages(Paper *p, int x, int y, int size); /* previous, "1/2", next or add */
void paper_draw_overlay(Paper *p);

bool paper_tap(Paper *p, int id);            /* true if the id was one of the paper's */
bool paper_event(Paper *p, const Event *ev); /* true if it was for the paper */
bool paper_busy(const Paper *p);             /* a gesture is in progress */
int  paper_timeout(const Paper *p);          /* how long to wait for the next event, -1 = forever */
void paper_idle(Paper *p);                   /* nothing came in that time */

#endif
