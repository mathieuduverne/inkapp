/* kit.c - see kit.h. */
#include "kit.h"

#include "../platform/io.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REST_MS 700 /* the pen rests: time to look at the page */

static void draw(Kit *k, RefreshMode mode)
{
	ui_begin(&k->ui);
	canvas_reset_clip(k->c);
	canvas_clear(k->c, GRAY_WHITE);
	k->app->draw(k);
	if (k->app->paper) paper_draw_overlay(&k->paper);
	screen_update(&k->screen, mode);
}

static void draw_for_paper(void *host, RefreshMode mode) { draw(host, mode); }

static char *ink_file(const Kit *k) { return path_join(k->data, "page.ink"); }

static void save(Kit *k)
{
	if (k->app->paper && k->unsaved) {
		char *path = ink_file(k);
		k->unsaved = !ink_save(k->paper.ink, path);
		free(path);
	}
	if (k->app->save) k->app->save(k);
}

/* Something may have been written, erased, or another page opened. */
static void notice(Kit *k)
{
	InkDoc *ink = k->app->paper ? k->paper.ink : NULL;
	if (!ink || (!ink->dirty && ink->cur == k->inkpage)) return;
	k->unsaved |= ink->dirty;
	ink->dirty = false;
	k->inkpage = ink->cur;
	k->changed = true;
	k->since   = time_ms();
}

static void tapped(Kit *k, int id)
{
	if (k->app->paper && paper_tap(&k->paper, id)) return;
	if (id == ID_KIT_CLOSE) k->quit = true;
	else if (k->app->tap) k->app->tap(k, id);
}

static void run(Kit *k)
{
	const KitApp *app     = k->app;
	int           pressed = 0;
	draw(k, REFRESH_FULL);
	while (!k->quit) {
		Event ev;
		int   timeout = app->paper ? paper_timeout(&k->paper) : -1, left = -1;
		if (k->changed && app->rest && !paper_busy(&k->paper)) {
			left = MB_MAX(0, REST_MS - (int) (time_ms() - k->since));
			if (!left) {
				k->changed = false;
				app->rest(k);
				draw(k, REFRESH_UI);
				continue;
			}
		}
		if (left >= 0 && (timeout < 0 || left < timeout)) timeout = left;
		if (!io_wait_event(&ev, timeout)) {
			if (timeout != left) paper_idle(&k->paper);
			continue;
		}
		if (app->paper && paper_event(&k->paper, &ev)) {
			notice(k);
			continue;
		}
		switch (ev.type) {
		case EV_PEN_DOWN:
		case EV_TOUCH_DOWN: /* show the tap at once: the next picture takes a moment */
			pressed = k->ui.pressed = ui_hit_test(&k->ui, ev.x, ev.y);
			if (pressed) draw(k, REFRESH_FAST);
			break;
		case EV_PEN_UP:
		case EV_TOUCH_UP: {
			int id  = pressed;
			pressed = k->ui.pressed = 0;
			if (!id) break;
			if (ui_hit_test(&k->ui, ev.x, ev.y) == id) tapped(k, id);
			notice(k);
			if (!k->quit) draw(k, REFRESH_UI);
			break;
		}
		case EV_KEY_NEXT:
		case EV_KEY_PREV:
			if (!app->page) break;
			app->page(k, ev.type == EV_KEY_NEXT ? 1 : -1);
			if (!k->quit) draw(k, REFRESH_UI);
			break;
		case EV_JOB:
			if (app->job) app->job(k, ev.x);
			draw(k, REFRESH_UI);
			break;
		case EV_KEY_POWER:
		case EV_SUSPEND: save(k); break;
		case EV_RESUME:
			screen_invalidate(&k->screen);
			draw(k, REFRESH_FULL);
			break;
		case EV_QUIT: k->quit = true; break;
		default: break;
		}
	}
	save(k);
}

int kit_run(int argc, char **argv, const KitApp *app)
{
	Kit         k    = { .app = app, .state = app->state };
	const char *root = NULL, *settings = NULL;
	for (int i = 1; i + 1 < argc; i++) {
		if (!strcmp(argv[i], "--root")) root = argv[++i];
		else if (!strcmp(argv[i], "--data")) k.data = argv[++i];
		else if (!strcmp(argv[i], "--settings")) settings = argv[++i];
	}
	if (!root || !k.data) {
		fprintf(stderr, "usage: %s --root DIR --data DIR [--settings FILE]\n", app->name);
		return 2;
	}
	dir_ensure(k.data);
	log_set_name(app->name);
	char *log = xasprintf("%s/%s.log", k.data, app->name), *fonts = path_join(root, "fonts");
	log_open_file(log);
	free(log);
	settings_load(&k.settings, settings);
	k.lang = settings_lang(&k.settings, SET_LANG, NULL);
	PlatformInfo info;
	bool         ok = fonts_init(fonts) && platform_init(argc, argv, &info);
	if (!ok) LOG_ERR("no fonts in %s, or no screen", fonts);
	free(fonts);
	if (!ok) return 1;
	screen_init(&k.screen, &info);
	k.c      = k.ui.c = k.screen.canvas;
	k.ui.dpi = info.dpi;
	if (app->paper) {
		char *models = path_join(root, "handwriting"), *path = ink_file(&k);
		recog_load_models(models);
		recog_set_language(settings_lang(&k.settings, SET_LANG_WRITING, k.lang));
		InkDoc *ink = ink_load(path);
		paper_init(&k.paper, &k.screen, &k.ui, path_join(k.data, "notebook.txt"), draw_for_paper, &k);
		paper_set_language(&k.paper, k.lang);
		paper_follow(&k.paper, &k.settings);
		k.changed = ink != NULL;
		k.since   = time_ms();
		paper_open(&k.paper, ink ? ink : ink_new());
		k.inkpage = k.paper.ink->cur;
		free(models);
		free(path);
	}
	if (app->open) app->open(&k);
	LOG_INFO("started");
	run(&k);
	platform_job_cancel();
	platform_shutdown(); /* Nickel gets its screen and its pen back */
	if (app->paper) {
		recog_unload_models();
		ink_free(k.paper.ink);
		paper_free(&k.paper);
	}
	screen_free(&k.screen);
	fonts_shutdown();
	settings_free(&k.settings);
	return 0;
}

void kit_quit(Kit *k) { k->quit = true; }

int kit_header(Kit *k, const char *title)
{
	UI *ui = &k->ui;
	draw_text(k->c, FONT_SERIF_BOLD, dp(ui, FS_TITLE), dp(ui, 60), dp(ui, 105), title, GRAY_BLACK);
	ui_icon_button(ui, ID_KIT_CLOSE, rect_make(k->c->w - dp(ui, 130), dp(ui, 20), dp(ui, 110), dp(ui, 110)), ICON_CLOSE, false, true);
	canvas_hline(k->c, 0, k->c->w - 1, dp(ui, 150), dp(ui, 2), GRAY_LIGHT);
	return dp(ui, 150);
}

void kit_new_page(Kit *k)
{
	if (++k->pages % settings_cleaning(&k->settings, 8) == 0) k->screen.want_full = true;
}

char *kit_read_text(Kit *k)
{
	int       n;
	RStroke  *ink = paper_writing(&k->paper, &n);
	RTextLine line[24];
	int       lines = n ? recog_text(ink, n, line, (int) MB_ARRAY_LEN(line)) : 0;
	StrBuf    all   = { 0 };
	for (int i = 0; i < lines; i++) sb_appendf(&all, "%s%s", i ? "\n" : "", line[i].text);
	if (lines) recog_text_free(line, lines);
	paper_writing_free(ink, n);
	return all.data ? all.data : xstrdup("");
}

char *kit_read_formula(Kit *k)
{
	int      n;
	RStroke *ink = paper_writing(&k->paper, &n);
	char    *tex = n ? recog_expression(ink, n) : NULL;
	paper_writing_free(ink, n);
	return tex ? tex : xstrdup("");
}
