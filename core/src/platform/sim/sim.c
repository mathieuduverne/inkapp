/*
 * sim.c - simulator: headless, or in a web browser (live.h).
 *
 * Usage: mathlab --live [PORT] [--size WxH] ...
 *        mathlab --sim SCRIPT [--shots DIR] [--size WxH] ...
 *
 * SCRIPT is a text file, one command per line:
 *   tap X Y              finger tap
 *   pen X1 Y1 X2 Y2 ...  a stylus stroke through the given points
 *   erase X1 Y1 X2 Y2 .. a stroke with the stylus eraser end
 *   highlight X1 Y1 ...  a stroke with the stylus button held (highlighter)
 *   shape X1 Y1 ...      a pen stroke that rests 0.7 s before lifting (shape recognition)
 *   wait MS              let MS milliseconds pass with no input
 *   swipe X1 Y1 X2 Y2    a finger sliding from one point to another
 *   hold X1 Y1 X2 Y2 ..  a stylus stroke that stays down, to see something being dragged
 *   lift X Y             the stylus leaves
 *   next | prev | power  physical buttons
 *   shot NAME            save the current screen as DIR/NAME.png
 *   # ...                comment
 * Each command is delivered after the app has processed the previous one.
 * When the script ends, the simulator sends EV_QUIT.
 *
 * Background jobs (platform_job_start) finish before the next scripted
 * command.
 */
#define STB_IMAGE_WRITE_IMPLEMENTATION
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../../../third_party/stb/stb_image_write.h"
#pragma GCC diagnostic pop

#include "../platform.h"
#include "../../gfx/palette.h"
#include "../trace.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Canvas *g_screen;      /* what the "panel" currently shows */
static FILE   *g_script;
static char   *g_shots = ".";
static Event   g_queue[4096];
static int     g_qhead, g_qtail;
static int     g_presents, g_full;
static uint32_t g_clock = 1000;

void sim_save_png(const Canvas *c, const char *path);

/* The colours of a screen that has some, three bytes per pixel. */
static uint8_t *sim_rgb(const Canvas *c)
{
	uint8_t *rgb = xmalloc((size_t) c->w * (size_t) c->h * 3);
	for (size_t i = 0; i < (size_t) c->w * (size_t) c->h; i++) {
		RGB v = tint_rgb(c->tint[i], c->px[i]);
		rgb[3 * i] = v.r, rgb[3 * i + 1] = v.g, rgb[3 * i + 2] = v.b;
	}
	return rgb;
}

#include "live.h"

static void enqueue(Event e)
{
	e.time = (g_clock += 16);
	g_queue[g_qtail++ % 4096] = e;
}

bool platform_init(int argc, char **argv, PlatformInfo *info)
{
	int         w = 1264, h = 1680, port = 0; /* Kobo Libra Colour */
	const char *script = NULL;
	/* the system trace, only when asked for (INKAPP_TRACE=FILE) */
	if (trace_open(getenv("INKAPP_TRACE"), log_name())) trace_line("app", "start (simulator)");
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--sim") && i + 1 < argc) script = argv[++i];
		else if (!strcmp(argv[i], "--shots") && i + 1 < argc) g_shots = argv[++i];
		else if (!strcmp(argv[i], "--live")) port = i + 1 < argc && atoi(argv[i + 1]) > 0 ? atoi(argv[++i]) : 8000;
		else if (!strcmp(argv[i], "--size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &w, &h);
	}
	if (script) {
		g_script = fopen(script, "r");
		if (!g_script) {
			LOG_ERR("cannot open script %s", script);
			return false;
		}
	}
	if (port && !live_open(port)) return false;
	if (!port) dir_ensure(g_shots);
	g_screen         = canvas_new(w, h);
	info->width      = w;
	info->height     = h;
	info->dpi        = 300;
	info->has_stylus = true;
	info->name       = "simulator";
	return true;
}

void platform_present(const Canvas *c, Rect r, RefreshMode mode)
{
	/* like the real panel: the fast waveform draws black and white, and leaves a pixel alone when asked for gray */
	for (int y = r.y; mode == REFRESH_FAST && y < r.y + r.h; y++)
		for (int x = r.x; x < r.x + r.w; x++) {
			size_t i = (size_t) y * (size_t) c->w + (size_t) x;
			if (!c->tint[i] && (c->px[i] >> 4 == 0 || c->px[i] >> 4 == 15)) g_screen->px[i] = c->px[i], g_screen->tint[i] = 0;
		}
	if (mode != REFRESH_FAST) canvas_copy_rect(g_screen, c, r);
	g_presents++;
	g_picture++;
	if (mode == REFRESH_FULL) g_full++;
}

static void parse_points_hold(char *args, EventType down, PenTool tool, int hold_ms)
{
	int   x, y, n = 0;
	char *p = args;
	int   consumed;
	while (sscanf(p, "%d %d%n", &x, &y, &consumed) == 2) {
		Event e = { .type = n == 0 ? down : down + 1, .x = x, .y = y, .pressure = 160, .tool = tool };
		enqueue(e);
		p += consumed;
		n++;
	}
	if (n && hold_ms) enqueue((Event) { .type = EV_NONE, .pressure = hold_ms }); /* time passes */
	if (n) {
		Event e = { .type = down + 2, .x = x, .y = y, .tool = tool };
		enqueue(e);
	}
}

static void parse_points(char *args, EventType down, PenTool tool) { parse_points_hold(args, down, tool, 0); }

/* Gray PNG, or RGB when the canvas holds coloured ink. */
void sim_save_png(const Canvas *c, const char *path)
{
	if (!canvas_has_tint(c, rect_make(0, 0, c->w, c->h))) {
		stbi_write_png(path, c->w, c->h, 1, c->px, c->w);
		return;
	}
	uint8_t *rgb = sim_rgb(c);
	stbi_write_png(path, c->w, c->h, 3, rgb, c->w * 3);
	free(rgb);
}

/* Read script lines until at least one event is queued (or the script ends). */
static bool refill(void)
{
	char line[4096];
	while (g_script && g_qhead == g_qtail && fgets(line, sizeof line, g_script)) {
		char *t = str_trim(line);
		if (!*t || *t == '#') continue;
		int x, y;
		if (sscanf(t, "tap %d %d", &x, &y) == 2) {
			Event d = { .type = EV_TOUCH_DOWN, .x = x, .y = y };
			Event u = { .type = EV_TOUCH_UP, .x = x, .y = y };
			enqueue(d);
			enqueue(u);
		} else if (str_starts_with(t, "pen ")) {
			parse_points(t + 4, EV_PEN_DOWN, PEN_TIP);
		} else if (str_starts_with(t, "hold ")) {
			parse_points(t + 5, EV_PEN_DOWN, PEN_TIP);
			g_qtail--; /* without the end */
		} else if (sscanf(t, "lift %d %d", &x, &y) == 2) {
			enqueue((Event) { .type = EV_PEN_UP, .x = x, .y = y });
		} else if (str_starts_with(t, "highlight ")) {
			parse_points(t + 10, EV_PEN_DOWN, PEN_HIGHLIGHTER);
		} else if (str_starts_with(t, "shape ")) {
			parse_points_hold(t + 6, EV_PEN_DOWN, PEN_TIP, 700);
		} else if (str_starts_with(t, "swipe ")) {
			parse_points(t + 6, EV_TOUCH_DOWN, PEN_TIP);
		} else if (sscanf(t, "wait %d", &x) == 1) {
			enqueue((Event) { .type = EV_NONE, .pressure = x });
		} else if (str_starts_with(t, "erase ")) {
			parse_points(t + 6, EV_PEN_DOWN, PEN_ERASER);
		} else if (!strcmp(t, "next")) {
			enqueue((Event) { .type = EV_KEY_NEXT });
		} else if (!strcmp(t, "prev")) {
			enqueue((Event) { .type = EV_KEY_PREV });
		} else if (!strcmp(t, "power")) {
			enqueue((Event) { .type = EV_KEY_POWER });
		} else if (str_starts_with(t, "shot ")) {
			char *path = xasprintf("%s/%s.png", g_shots, str_trim(t + 5));
			sim_save_png(g_screen, path);
			LOG_INFO("screenshot %s", path);
			free(path);
		} else {
			LOG_WARN("sim: unknown command '%s'", t);
		}
	}
	return g_qhead != g_qtail;
}

bool platform_wait_event(Event *ev, int timeout_ms)
{
	if (g_live >= 0) return live_wait_event(ev, timeout_ms);
	/* A running job finishes before the next scripted input: scripts stay
	 * deterministic whatever the speed of the machine. */
	if (job_fd() >= 0) {
		while (!job_collect(ev)) {}
		return true;
	}
	if (g_qhead == g_qtail && !refill()) {
		*ev = (Event) { .type = EV_QUIT };
		return true;
	}
	*ev = g_queue[g_qhead++ % 4096];
	if (ev->type == EV_NONE) { /* a pause: the app sees a timeout */
		time_skip((uint32_t) ev->pressure);
		return false;
	}
	return true;
}

void platform_keep_screen(bool keep) { (void) keep; }

void platform_stay_awake(void) { }

void platform_shutdown(void)
{
	LOG_INFO("sim: %d presents (%d full refreshes)", g_presents, g_full);
	if (g_script) fclose(g_script);
	canvas_free(g_screen);
}

/* Used by `mathlab --preview DIR` (simulator build only). */

