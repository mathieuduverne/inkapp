/*
 * screen.h - what an app needs to draw a screen and send only what changed.
 *
 *   draw the whole screen into s->canvas, then screen_update(s, REFRESH_UI)
 *
 * screen_update compares the canvas with what the panel shows (s->shown),
 * groups the changed rows into bands and refreshes each band's changed
 * columns, so a new button at the bottom and a new line at the top do not
 * refresh everything between them. A fast refresh shows black and white
 * only (canvas_show_fast); the next normal one brings the grays. Every
 * refresh goes through io_present (io.h).
 */
#ifndef MB_PLATFORM_SCREEN_H
#define MB_PLATFORM_SCREEN_H

#include "platform.h"

typedef struct {
	Canvas      *canvas;    /* draw here */
	Canvas      *shown;     /* what the panel shows */
	bool         want_full; /* next update is a full (flashing) refresh */
	Rect         ink_debt;  /* fresh ink not settled yet */
	PlatformInfo info;
} Screen;

void screen_init(Screen *s, const PlatformInfo *info);
void screen_free(Screen *s);
/* Sends what changed; REFRESH_FULL sends the whole screen with a flash. */
void screen_update(Screen *s, RefreshMode mode);
/* Sends one rectangle as it is in the canvas. */
void screen_present(Screen *s, Rect r, RefreshMode mode);
/* Fresh pen ink: as drawn, with the fast waveform. Its soft edges and the
 * dots around it come back with screen_settle, once the pen rests. */
void screen_present_ink(Screen *s, Rect r);
void screen_settle(Screen *s);
/* After EV_RESUME: the panel content is unknown, refresh everything. */
void screen_invalidate(Screen *s);

#endif
