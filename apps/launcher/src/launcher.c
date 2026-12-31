/*
 * launcher.c - "inkapp": the list of inkapp apps on the Kobo.
 *
 *   launcher [--root DIR] [--data DIR]   (simulator: --sim SCRIPT ...)
 *
 * Shows every installed app: a folder with an app.txt that says what it is and
 * a start script (util/apps.h). Apps come and go with Sync. Programs that are
 * not packages go in ROOT/apps.txt, a file that is the owner's own, one per
 * line:
 *
 *   name|icon|description|command
 *
 * icon is one character drawn large (e.g. ♚ or ∑); command is run by
 * /bin/sh from ROOT. Lines starting with # are ignored, and so are lines whose
 * program does not exist or is in the list already.
 *
 * Sync (apps/sync) has its own place at the bottom, with what can be updated
 * as far as it has seen.
 *
 * The Settings (settings_page.c) are in DATA/settings.txt, for all the apps.
 * One of them turns the debug version (docs/debug.md) on and off: it is on
 * while DATA/debug exists. When it has changed, the launcher prints "restart"
 * as the page closes, and inkapp.sh starts it again that way.
 *
 * On a tap the launcher prints the command on stdout and exits 0; the close
 * button exits 1. inkapp.sh runs the command and shows the launcher again
 * when the app quits, so each program has the screen and the input devices
 * to itself while it runs (logs go to stderr and ROOT/data/launcher.log).
 */
#include "settings_page.h"

#include "gfx/font.h"
#include "platform/screen.h"
#include "platform/io.h"
#include "ui/ui.h"
#include "util/apps.h"
#include "util/utf8.h"
#include "util/util.h"

#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
	char *name, *icon, *desc, *cmd;
} AppEntry;

#define SYNC_CMD "sync/sync.sh"
#define RESTART_CMD "restart" /* for inkapp.sh */

enum { ID_CLOSE = 1, ID_SETTINGS, ID_SYNC, ID_PREV, ID_NEXT, ID_APP = 100 };

static AppEntry g_apps[MAX_APPS];
static int      g_napps, g_page;
static bool     g_fr, g_mathlab; /* Math Lab is installed */
static char    *g_news; /* what Sync can update, NULL for nothing */
static Settings g_settings;

static const char *tr(const char *en, const char *fr) { return g_fr ? fr : en; }

/* First word of the command: a path that exists, seen from ROOT. */
static char *program_of(const char *root, const char *cmd)
{
	char first[1024];
	if (sscanf(cmd, "%1023s", first) != 1) return NULL;
	char *p = first[0] == '/' ? xstrdup(first) : path_join(root, first), *real = realpath(p, NULL);
	free(p);
	return real;
}

static bool listed(const char *root, const char *program)
{
	bool found = false;
	for (int i = 0; i < g_napps && !found; i++) {
		char *p = program_of(root, g_apps[i].cmd);
		found   = p && !strcmp(p, program);
		free(p);
	}
	return found;
}

static void add_app(char *name, char *icon, char *desc, char *cmd)
{
	g_apps[g_napps++] = (AppEntry) { name, icon ? icon : xstrdup("●"), desc ? desc : xstrdup(""), cmd };
}

static void load_installed(const char *adds)
{
	App apps[MAX_APPS];
	int n = apps_list(adds, apps);
	for (int i = 0; i < n; i++) {
		App  *a    = &apps[i];
		g_mathlab |= !strcmp(a->id, "mathlab");
		char *name = app_value_in(a->text, "name", g_fr);
		if (a->starts && name) { /* without a name: from version 0.3, still in apps.txt */
			char *dir = app_folder(adds, a->id);
			add_app(name, app_value(a->text, "icon"), app_value_in(a->text, "about", g_fr), xasprintf("%s/%s.sh", dir, a->id));
			free(dir);
		} else free(name);
		app_free(a);
	}
}

static void load_own_list(const char *path, const char *root)
{
	char *txt = file_read_all(path, NULL), *save = NULL;
	for (char *line = txt ? strtok_r(txt, "\n", &save) : NULL; line && g_napps < MAX_APPS; line = strtok_r(NULL, "\n", &save)) {
		line = str_trim(line);
		if (!*line || *line == '#') continue;
		char *f[4] = { line + (*line == '?'), NULL, NULL, NULL }; /* "?": from version 0.3, "hide it when missing" */
		int   n    = 1;
		for (; n < 4; n++) {
			char *bar = strchr(f[n - 1], '|');
			if (!bar) break;
			*bar = 0;
			f[n] = bar + 1;
		}
		if (n < 4) {
			LOG_WARN("%s: line ignored (expected name|icon|description|command): %s", path, line);
			continue;
		}
		char *program = program_of(root, f[3]);
		/* Math Lab took the old Math Workbook over; Sync has its own place */
		if (program && !strstr(program, "/mathbook/mathbook.sh") && !strstr(program, "/" SYNC_CMD) && !listed(root, program))
			add_app(xstrdup(str_trim(f[0])), xstrdup(str_trim(f[1])), xstrdup(str_trim(f[2])), xstrdup(str_trim(f[3])));
		free(program);
	}
	free(txt);
}

/* What Sync last saw (helper/releases.go, store.txt), against what is installed. */
static void look_for_news(const char *adds)
{
	char *p = path_join(adds, "inkapp/sync/data/store.txt"), *txt = file_read_all(p, NULL), *save = NULL;
	char  id[32] = "", name[64] = "", name_fr[64] = "", one[160] = "", newest[64];
	bool  first = false;
	int   count = 0;
	for (char *l = txt ? strtok_r(txt, "\n", &save) : NULL; l; l = strtok_r(NULL, "\n", &save)) {
		if (sscanf(l, "@ %31s", id) == 1) first = true, name[0] = name_fr[0] = 0;
		else if (str_starts_with(l, "name=")) snprintf(name, sizeof name, "%s", l + 5);
		else if (g_fr && str_starts_with(l, "name-fr=")) snprintf(name_fr, sizeof name_fr, "%s", l + 8);
		else if (first && sscanf(l, "= %63s", newest) == 1) {
			App a;
			first = false;
			if (app_read(&a, adds, id) && version_compare(newest, a.version) > 0 && ++count == 1)
				snprintf(one, sizeof one, "%s %s", name_fr[0] ? name_fr : name, newest);
			app_free(&a);
		}
	}
	if (count == 1) g_news = xasprintf(tr("%s is available", "%s est disponible"), one);
	if (count > 1) g_news = xasprintf(tr("%d updates", "%d mises à jour"), count);
	free(txt);
	free(p);
}

/* Everything shown, in the language of the moment. */
static void load(const char *root)
{
	while (g_napps) {
		AppEntry *a = &g_apps[--g_napps];
		free(a->name), free(a->icon), free(a->desc), free(a->cmd);
	}
	free(g_news);
	g_news    = NULL;
	g_mathlab = false;
	g_fr      = !strcmp(settings_lang(&g_settings, SET_LANG, NULL), "fr");
	char *up  = path_join(root, ".."), *adds = realpath(up, NULL), *own = path_join(root, "apps.txt");
	load_installed(adds ? adds : up);
	load_own_list(own, root);
	look_for_news(adds ? adds : up);
	LOG_INFO("%d app(s), in %s", g_napps, g_fr ? "fr" : "en");
	free(own);
	free(adds);
	free(up);
}

static Rect sync_rect(const Canvas *c, const UI *ui)
{
	int m = dp(ui, 40), h = dp(ui, 150);
	return rect_make(m, c->h - h - m, c->w - 2 * m, h);
}

static void render_sync(Canvas *c, UI *ui)
{
	Rect        r    = sync_rect(c, ui);
	bool        pr   = ui->pressed == ID_SYNC;
	uint8_t     fg   = pr ? GRAY_WHITE : GRAY_BLACK;
	const char *line = g_news ? g_news : tr("Notes, apps, updates", "Notes, apps, mises à jour");
	int         px = dp(ui, FS_LABEL), font = g_news ? FONT_SANS_BOLD : FONT_SANS;
	canvas_round_rect(c, r, dp(ui, 24), pr ? GRAY_BLACK : GRAY_WHITE, dp(ui, g_news ? 4 : 3), g_news ? GRAY_BLACK : GRAY_LIGHT);
	draw_text(c, FONT_SANS_BOLD, dp(ui, FS_BODY), r.x + dp(ui, 45), r.y + dp(ui, 90), tr("Sync", "Synchroniser"), fg);
	draw_text(c, font, px, r.x + r.w - dp(ui, 45) - text_width(font, px, line), r.y + dp(ui, 88), line,
	          pr ? GRAY_WHITE : g_news ? GRAY_BLACK : GRAY_DARK);
	ui_hit(ui, ID_SYNC, r);
}

/* Written for debug.sh, which every start script reads. */
static void switch_debug(const char *datadir, bool on)
{
	char *p  = path_join(datadir, "debug");
	bool  ok = on ? file_write_atomic(p, "", 0) : unlink(p) == 0 || !file_exists(p);
	if (!ok) LOG_WARN("cannot change %s", p);
	free(p);
}

static void render_list(Canvas *c, UI *ui)
{
	ui_icon_button(ui, ID_CLOSE, rect_make(c->w - dp(ui, 130), dp(ui, 20), dp(ui, 110), dp(ui, 110)), ICON_CLOSE, false, true);
	draw_text(c, FONT_SERIF_BOLD, dp(ui, FS_TITLE), dp(ui, 60), dp(ui, 105), debug_on() ? "inkapp debug" : "inkapp", GRAY_BLACK);
	ui_button(ui, ID_SETTINGS, rect_make(c->w - dp(ui, 400), dp(ui, 26), dp(ui, 240), dp(ui, 96)), tr("Settings", "Réglages"), BTN_QUIET);
	render_sync(c, ui);
	canvas_hline(c, 0, c->w - 1, dp(ui, 150), dp(ui, 2), GRAY_LIGHT);
	if (!g_napps) {
		draw_text_centered(c, FONT_SANS, dp(ui, FS_BODY), rect_make(0, dp(ui, 400), c->w, dp(ui, 60)), tr("No apps yet: choose some in Sync", "Aucune app : choisis-en dans Synchroniser"), GRAY_DARK);
		return;
	}
	int m = dp(ui, 40), h = dp(ui, 210), gap = dp(ui, 30), y = dp(ui, 190);
	int bottom = sync_rect(c, ui).y, fit = MB_MAX(1, (bottom - y) / (h + gap)), first = 0;
	if (g_napps > fit) { /* more than one page */
		int  s = dp(ui, 110), at = bottom - s - dp(ui, 20);
		char say[32];
		fit    = MB_MAX(1, (at - y) / (h + gap));
		int pages = (g_napps + fit - 1) / fit;
		g_page = MB_MAX(0, MB_MIN(g_page, pages - 1));
		first  = g_page * fit;
		snprintf(say, sizeof say, "%d / %d", g_page + 1, pages);
		ui_icon_button(ui, ID_PREV, rect_make(c->w / 2 - dp(ui, 220), at, s, s), ICON_PREV, false, g_page > 0);
		ui_icon_button(ui, ID_NEXT, rect_make(c->w / 2 + dp(ui, 110), at, s, s), ICON_NEXT, false, g_page + 1 < pages);
		draw_text_centered(c, FONT_SANS, dp(ui, FS_LABEL), rect_make(c->w / 2 - dp(ui, 110), at, dp(ui, 220), s), say, GRAY_DARK);
	} else g_page = 0;
	for (int i = first; i < g_napps && i < first + fit; i++, y += h + gap) {
		AppEntry *a  = &g_apps[i];
		Rect      r  = rect_make(m, y, c->w - 2 * m, h);
		/* pressed (the tap that opens it): inverted, the classic e-ink feedback */
		bool      pr = ui->pressed == ID_APP + i;
		uint8_t   bg = pr ? GRAY_BLACK : GRAY_WHITE;
		uint8_t   fg = pr ? GRAY_WHITE : GRAY_BLACK;
		canvas_round_rect(c, r, dp(ui, 24), bg, dp(ui, 4), GRAY_BLACK);
		Rect ic = rect_make(r.x + dp(ui, 25), r.y + dp(ui, 25), h - dp(ui, 50), h - dp(ui, 50));
		canvas_round_rect(c, ic, dp(ui, 20), pr ? GRAY_WHITE : GRAY_BLACK, 0, 0);
		const char *ip = a->icon;
		uint32_t    cp = utf8_next(&ip);
		char        one[8] = { 0 };
		utf8_encode(cp, one);
		draw_text_centered(c, FONT_SANS_BOLD, ic.h * 6 / 10, ic, one, pr ? GRAY_BLACK : GRAY_WHITE);
		int   tx   = ic.x + ic.w + dp(ui, 35), tw = r.x + r.w - tx - dp(ui, 25);
		char *name = text_ellipsize(FONT_SANS_BOLD, dp(ui, FS_HEADING), a->name, tw);
		draw_text(c, FONT_SANS_BOLD, dp(ui, FS_HEADING), tx, r.y + dp(ui, 90), name, fg);
		free(name);
		char *desc = text_ellipsize(FONT_SANS, dp(ui, FS_LABEL), a->desc, tw);
		draw_text(c, FONT_SANS, dp(ui, FS_LABEL), tx, r.y + dp(ui, 160), desc, pr ? GRAY_WHITE : GRAY_DARK);
		free(desc);
		ui_hit(ui, ID_APP + i, r);
	}
}

/* A flash wipes the traces of the page before. */
static bool new_screen_flash(void) { return g_settings.v[SET_CLEANING] != CLEANING_RARELY; }

/* The list, or the Settings when page is not NULL. */
static void show(Screen *s, UI *ui, const SettingsPage *page, RefreshMode mode)
{
	ui_begin(ui);
	canvas_reset_clip(s->canvas);
	canvas_clear(s->canvas, GRAY_WHITE);
	if (page) settings_page_draw(ui, page);
	else render_list(s->canvas, ui);
	screen_update(s, mode);
}

typedef enum { PAGE_BACK, PAGE_RESTART, PAGE_END } PageEnd;

/* Stays until the arrow. */
static PageEnd settings_page(Screen *s, UI *ui, const char *root, const char *datadir)
{
	SettingsPage page = { .set = &g_settings, .fr = g_fr, .mathlab = g_mathlab, .debug = debug_on() };
	PageEnd      end  = PAGE_BACK;
	Event        ev;
	ui->pressed  = 0;
	s->want_full = new_screen_flash();
	show(s, ui, &page, REFRESH_UI);
	for (;;) {
		if (!io_wait_event(&ev, -1)) continue;
		if (ev.type == EV_QUIT) {
			end = PAGE_END;
			break;
		}
		if (ev.type == EV_RESUME) screen_invalidate(s);
		else if (ev.type == EV_TOUCH_DOWN || ev.type == EV_PEN_DOWN) {
			int id = ui_hit_test(ui, ev.x, ev.y);
			if (id == ID_SETTINGS_BACK) break;
			if (!settings_page_tap(&page, id)) continue;
			load(root); /* the list, in the language of now */
			page.fr = g_fr;
		} else continue;
		show(s, ui, &page, REFRESH_UI);
	}
	s->want_full = new_screen_flash();
	if (page.debug != debug_on()) {
		switch_debug(datadir, page.debug);
		if (end == PAGE_BACK) end = PAGE_RESTART;
	}
	return end;
}

int main(int argc, char **argv)
{
	const char *root = NULL, *data = NULL;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--root") && i + 1 < argc) root = argv[++i];
		else if (!strcmp(argv[i], "--data") && i + 1 < argc) data = argv[++i];
		else if (!strcmp(argv[i], "--help")) {
			puts("usage: launcher [--root DIR] [--data DIR]");
			return 0;
		}
	}
	log_set_name("launcher");
	char *rootdir = root ? xstrdup(root) : exe_dir(argv[0]);
	char *datadir = data ? xstrdup(data) : path_join(rootdir, "data");
	dir_ensure(datadir);
	char *log = path_join(datadir, "launcher.log");
	log_open_file(log);
	free(log);
	char *fonts = path_join(rootdir, "fonts");
	if (!fonts_init(fonts)) {
		LOG_ERR("fonts missing in %s", fonts);
		return 2;
	}
	free(fonts);
	char *settings = path_join(datadir, "settings.txt");
	settings_load(&g_settings, settings);
	/* apps built before v0.5.0 follow the Kobo when nothing is written: tell them */
	if (!g_settings.lang_saved) settings_set(&g_settings, SET_LANG, LANG_ENGLISH);
	free(settings);
	load(rootdir);

	PlatformInfo info;
	if (!platform_init(argc, argv, &info)) return 2;
	Screen s;
	UI     ui = { 0 };
	screen_init(&s, &info);
	ui.c   = s.canvas;
	ui.dpi = info.dpi;
	show(&s, &ui, NULL, REFRESH_UI);

	const char *cmd = NULL;
	for (bool quit = false; !quit;) {
		Event ev;
		if (!io_wait_event(&ev, -1)) continue;
		switch (ev.type) {
		case EV_TOUCH_DOWN:
		case EV_PEN_DOWN: {
			int id = ui_hit_test(&ui, ev.x, ev.y);
			if (id == ID_PREV || id == ID_NEXT) {
				g_page += id == ID_NEXT ? 1 : -1;
				show(&s, &ui, NULL, REFRESH_UI);
				break;
			}
			if (id != ID_SETTINGS && id != ID_CLOSE && id != ID_SYNC && (id < ID_APP || id >= ID_APP + g_napps)) break;
			/* show the tap at once: the next screen takes a moment */
			ui.pressed = id;
			show(&s, &ui, NULL, REFRESH_FAST);
			if (id == ID_SETTINGS) {
				PageEnd end = settings_page(&s, &ui, rootdir, datadir);
				if (end == PAGE_BACK) {
					show(&s, &ui, NULL, REFRESH_UI);
					break;
				}
				if (end == PAGE_RESTART) cmd = RESTART_CMD;
			} else if (id == ID_SYNC) cmd = SYNC_CMD;
			else if (id >= ID_APP) cmd = g_apps[id - ID_APP].cmd;
			quit = true;
			break;
		}
		case EV_KEY_NEXT:
		case EV_KEY_PREV:
			g_page += ev.type == EV_KEY_NEXT ? 1 : -1;
			show(&s, &ui, NULL, REFRESH_UI);
			break;
		case EV_RESUME:
			screen_invalidate(&s);
			show(&s, &ui, NULL, REFRESH_UI);
			break;
		case EV_QUIT: quit = true; break;
		default: break;
		}
	}
	/* inside inkapp: starting an app leaves the list on screen for it to draw
	 * over; closing the list puts Nickel's screen back */
	platform_keep_screen(cmd != NULL);
	platform_shutdown();
	screen_free(&s);
	fonts_shutdown();
	if (cmd) {
		LOG_INFO("starting %s", cmd);
		printf("%s\n", cmd);
		fflush(stdout);
	}
	free(datadir);
	free(rootdir);
	settings_free(&g_settings);
	return cmd ? 0 : 1;
}
