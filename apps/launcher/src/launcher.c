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
 * The switch at the bottom turns the debug version (docs/debug.md) on and off:
 * it is on while DATA/debug exists. The launcher then prints "restart", and
 * inkapp.sh starts it again that way.
 *
 * English or French: the language chosen in Math Lab, which the button at the
 * top changes for both (.adds/mathlab/data/settings.txt).
 *
 * On a tap the launcher prints the command on stdout and exits 0; the close
 * button exits 1. inkapp.sh runs the command and shows the launcher again
 * when the app quits, so each program has the screen and the input devices
 * to itself while it runs (logs go to stderr and ROOT/data/launcher.log).
 */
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

enum { ID_CLOSE = 1, ID_LANG, ID_SYNC, ID_DEBUG, ID_APP = 100 };

static AppEntry g_apps[MAX_APPS];
static int      g_napps;
static bool     g_fr;
static char    *g_news; /* what Sync can update, NULL for nothing */
static char    *g_settings;

static const char *tr(const char *en, const char *fr) { return g_fr ? fr : en; }

static void read_language(void)
{
	char *txt = file_read_all(g_settings, NULL), *save = NULL;
	for (char *l = txt ? strtok_r(txt, "\n", &save) : NULL; l; l = strtok_r(NULL, "\n", &save))
		if (str_starts_with(l, "lang ")) g_fr = str_starts_with(l, "lang fr");
	free(txt);
}

/* Changes the "lang" line; the others are Math Lab's own. */
static void change_language(void)
{
	g_fr          = !g_fr;
	StrBuf out    = { 0 };
	char  *txt    = file_read_all(g_settings, NULL), *save = NULL;
	sb_appendf(&out, "lang %s\n", g_fr ? "fr" : "en");
	for (char *l = txt ? strtok_r(txt, "\n", &save) : NULL; l; l = strtok_r(NULL, "\n", &save))
		if (!str_starts_with(l, "lang ")) sb_appendf(&out, "%s\n", l);
	char *dir = xstrdup(g_settings);
	dir_ensure(dirname(dir));
	if (!file_write_atomic(g_settings, out.data, out.len)) LOG_WARN("cannot write %s", g_settings);
	free(dir);
	free(txt);
	sb_free(&out);
}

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
	g_news     = NULL;
	char *up   = path_join(root, ".."), *adds = realpath(up, NULL), *own = path_join(root, "apps.txt");
	load_installed(adds ? adds : up);
	load_own_list(own, root);
	look_for_news(adds ? adds : up);
	LOG_INFO("%d app(s)", g_napps);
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

static Rect debug_rect(const Canvas *c, const UI *ui)
{
	int m = dp(ui, 40), h = dp(ui, 104);
	return rect_make(m, sync_rect(c, ui).y - h - dp(ui, 10), c->w - 2 * m, h);
}

/* A quiet line with a switch: black, knob on the right when on. */
static void render_debug(Canvas *c, UI *ui)
{
	Rect r  = debug_rect(c, ui);
	bool on = debug_on() != (ui->pressed == ID_DEBUG); /* the tap shows at once */
	int  px = dp(ui, FS_LABEL), base = r.y + dp(ui, 64), x = r.x + dp(ui, 45);
	draw_text(c, FONT_SANS_BOLD, px, x, base, tr("Debug mode", "Mode debug"), GRAY_DARK);
	x += (int) text_width(FONT_SANS_BOLD, px, tr("Debug mode", "Mode debug")) + dp(ui, 30);
	draw_text(c, FONT_SANS, dp(ui, FS_SMALL), x, base, tr("Test tools and a technical log", "Outils de test et journal technique"), GRAY_DARK);
	Rect sw   = rect_make(r.x + r.w - dp(ui, 45 + 104), r.y + dp(ui, 24), dp(ui, 104), dp(ui, 56));
	int  k    = sw.h - dp(ui, 20);
	Rect knob = rect_make(on ? sw.x + sw.w - k - dp(ui, 10) : sw.x + dp(ui, 10), sw.y + dp(ui, 10), k, k);
	canvas_round_rect(c, sw, sw.h / 2, on ? GRAY_BLACK : GRAY_WHITE, dp(ui, 3), on ? GRAY_BLACK : GRAY_DARK);
	canvas_round_rect(c, knob, k / 2, on ? GRAY_WHITE : GRAY_DARK, 0, 0);
	ui_hit(ui, ID_DEBUG, r);
}

/* Written for debug.sh, which every start script reads. */
static void switch_debug(const char *datadir)
{
	char *p  = path_join(datadir, "debug");
	bool  ok = debug_on() ? unlink(p) == 0 || !file_exists(p) : file_write_atomic(p, "", 0);
	if (!ok) LOG_WARN("cannot change %s", p);
	free(p);
}

static void render(Screen *s, UI *ui)
{
	Canvas *c = s->canvas;
	ui_begin(ui);
	canvas_reset_clip(c);
	canvas_clear(c, GRAY_WHITE);
	ui_icon_button(ui, ID_CLOSE, rect_make(c->w - dp(ui, 130), dp(ui, 20), dp(ui, 110), dp(ui, 110)), ICON_CLOSE, false, true);
	draw_text(c, FONT_SERIF_BOLD, dp(ui, FS_TITLE), dp(ui, 60), dp(ui, 105), debug_on() ? "inkapp debug" : "inkapp", GRAY_BLACK);
	ui_button(ui, ID_LANG, rect_make(c->w - dp(ui, 400), dp(ui, 30), dp(ui, 240), dp(ui, 90)), g_fr ? "English" : "Français", BTN_QUIET);
	render_sync(c, ui);
	render_debug(c, ui);
	canvas_hline(c, 0, c->w - 1, dp(ui, 150), dp(ui, 2), GRAY_LIGHT);
	if (!g_napps) {
		draw_text_centered(c, FONT_SANS, dp(ui, FS_BODY), rect_make(0, dp(ui, 400), c->w, dp(ui, 60)), tr("No apps yet: choose some in Sync", "Aucune app : choisis-en dans Synchroniser"), GRAY_DARK);
		return;
	}
	int m = dp(ui, 40), h = dp(ui, 210), gap = dp(ui, 30), y = dp(ui, 190);
	int bottom = debug_rect(c, ui).y;
	for (int i = 0; i < g_napps && y + h < bottom; i++, y += h + gap) {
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
	g_settings = path_join(rootdir, "../mathlab/data/settings.txt");
	read_language();
	load(rootdir);

	PlatformInfo info;
	if (!platform_init(argc, argv, &info)) return 2;
	Screen s;
	UI     ui = { 0 };
	screen_init(&s, &info);
	ui.c   = s.canvas;
	ui.dpi = info.dpi;
	render(&s, &ui);
	screen_update(&s, REFRESH_UI);

	int         chosen = -1;
	const char *cmd    = NULL;
	for (bool quit = false; !quit;) {
		Event ev;
		if (!io_wait_event(&ev, -1)) continue;
		switch (ev.type) {
		case EV_TOUCH_DOWN:
		case EV_PEN_DOWN: {
			int id = ui_hit_test(&ui, ev.x, ev.y);
			if (id == ID_LANG) {
				change_language();
				load(rootdir);
				render(&s, &ui);
				screen_update(&s, REFRESH_UI);
				break;
			}
			if (id == ID_CLOSE || id == ID_SYNC || id == ID_DEBUG || (id >= ID_APP && id < ID_APP + g_napps)) {
				/* show the tap at once: the next screen takes a moment */
				ui.pressed = id;
				render(&s, &ui);
				screen_update(&s, REFRESH_FAST);
				quit = true;
				if (id >= ID_APP) chosen = id - ID_APP;
				cmd = id == ID_SYNC ? SYNC_CMD : id == ID_DEBUG ? RESTART_CMD : chosen >= 0 ? g_apps[chosen].cmd : NULL;
				if (id == ID_DEBUG) switch_debug(datadir);
			}
			break;
		}
		case EV_RESUME:
			screen_invalidate(&s);
			render(&s, &ui);
			screen_update(&s, REFRESH_UI);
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
	free(g_settings);
	return cmd ? 0 : 1;
}
