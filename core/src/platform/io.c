/* io.c - see io.h. */
#include "io.h"
#include "trace.h"

#include <stdlib.h>
#include <unistd.h>

static const char *const EVENTS[] = {
	[EV_NONE] = "none",           [EV_TOUCH_DOWN] = "touch-down", [EV_TOUCH_MOVE] = "touch-move",
	[EV_TOUCH_UP] = "touch-up",   [EV_PEN_DOWN] = "pen-down",     [EV_PEN_MOVE] = "pen-move",
	[EV_PEN_UP] = "pen-up",       [EV_KEY_NEXT] = "key-next",     [EV_KEY_PREV] = "key-prev",
	[EV_KEY_POWER] = "key-power", [EV_QUIT] = "quit",             [EV_SUSPEND] = "suspend",
	[EV_RESUME] = "resume",       [EV_JOB] = "job",
};

static const char *const MODES[] = { [REFRESH_UI] = "ui", [REFRESH_FAST] = "fast", [REFRESH_FULL] = "full" };

void io_present(const Canvas *c, Rect r, RefreshMode mode)
{
	platform_present(c, r, mode);
	static bool shown;
	if (!shown) {
		const char *trial = getenv("INKAPP_TRIAL");
		if (trial && *trial) unlink(trial);
		shown = true;
	}
	if (trace_on()) trace_line("present", "%d,%d %dx%d %s", r.x, r.y, r.w, r.h, MODES[mode]);
}

bool io_wait_event(Event *ev, int timeout_ms)
{
	bool got = platform_wait_event(ev, timeout_ms);
	if (got && trace_on()) {
		if (ev->type == EV_PEN_MOVE || ev->type == EV_TOUCH_MOVE)
			trace_line("ev", "%s %d,%d p=%d", EVENTS[ev->type], ev->x, ev->y, ev->pressure);
		else trace_line("ev", "%s %d,%d p=%d tool=%d", EVENTS[ev->type], ev->x, ev->y, ev->pressure, (int) ev->tool);
	}
	return got;
}
