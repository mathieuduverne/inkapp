/* app.c - app core: event loop, screen dispatch and e-ink refresh policy. */
#include "app.h"
#include "recog/recog.h"
#include "strings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Every N screen changes, do one flashing refresh to clear ghosting. */
#define FULL_REFRESH_EVERY 8

static void render(App *a)
{
	ui_begin(&a->ui);
	canvas_reset_clip(a->canvas);
	canvas_clear(a->canvas, GRAY_WHITE);
	switch (a->screen) {
	case SCR_HOME: home_render(a); break;
	case SCR_COURSE: course_render(a); break;
	case SCR_LESSON: lesson_render(a); break;
	case SCR_SUMMARY: summary_render(a); break;
	}
	canvas_reset_clip(a->canvas);
}

void app_refresh(App *a, RefreshMode mode)
{
	render(a);
	screen_update(&a->panel, mode);
}

void app_navigated(App *a)
{
	a->ui.pressed = 0;
	if (++a->nav_count >= FULL_REFRESH_EVERY) {
		a->nav_count = 0;
		a->panel.want_full = true;
	}
}

void app_go(App *a, ScreenId s)
{
	a->screen    = s;
	a->list_page = 0;
	app_navigated(a);
}

static void app_save(App *a)
{
	if (a->screen == SCR_LESSON && a->paper.ink && a->paper.ink->dirty && a->run.ink_path) {
		if (ink_save(a->paper.ink, a->run.ink_path)) a->paper.ink->dirty = false;
	}
	progress_save(a->prog);
}

/* ---- settings ------------------------------------------------------------------ */

void app_settings_load(App *a)
{
	a->lang    = LANG_EN;
	char *path = path_join(a->data_dir, "settings.txt");
	char *data = file_read_all(path, NULL);
	free(path);
	for (char *line = data ? strtok(data, "\n") : NULL; line; line = strtok(NULL, "\n")) {
		char code[16];
		if (sscanf(line, "lang %15s", code) == 1 && lang_from_code(code) < LANG_COUNT) a->lang = lang_from_code(code);
	}
	free(data);
	strings_set_lang(a->lang);
}

static void app_settings_save(App *a)
{
	char *txt  = xasprintf("lang %s\n", LANG_CODES[a->lang]);
	char *path = path_join(a->data_dir, "settings.txt");
	file_write_atomic(path, txt, strlen(txt));
	free(path);
	free(txt);
}

void app_set_lang(App *a, Lang lang)
{
	if (lang >= LANG_COUNT || lang == a->lang) return;
	a->lang = lang;
	strings_set_lang(lang);
	recog_set_language(LANG_CODES[lang]);
	paper_set_language(&a->paper, LANG_CODES[lang]);
	app_settings_save(a);
	LOG_INFO("language: %s", LANG_CODES[lang]);
}

Lang lang_other(Lang lang) { return lang == LANG_EN ? LANG_FR : LANG_EN; }

void draw_top_bar(App *a, const char *title, int title_end)
{
	UI  *ui = &a->ui;
	int  W  = a->canvas->w;
	int  h  = dp(ui, 120);
	ui_icon_button(ui, ID_BACK, rect_make(0, 0, h, h), ICON_BACK, false, true);
	int   px = dp(ui, FS_LABEL);
	char *t  = text_ellipsize(FONT_SANS_BOLD, px, title, title_end - h);
	draw_text(a->canvas, FONT_SANS_BOLD, px, (float) h, (h + px * 7 / 10) / 2, t, GRAY_BLACK);
	free(t);
	canvas_hline(a->canvas, 0, W, h - 1, dp(ui, 2), GRAY_LIGHT);
}

/* ---- event loop ---------------------------------------------------------------- */

static void tap(App *a, int id)
{
	switch (a->screen) {
	case SCR_HOME: home_tap(a, id); break;
	case SCR_COURSE: course_tap(a, id); break;
	case SCR_LESSON: lesson_tap(a, id); break;
	case SCR_SUMMARY: summary_tap(a, id); break;
	}
}

static void key(App *a, EventType k)
{
	if (a->screen == SCR_LESSON) {
		lesson_key(a, k);
		return;
	}
	/* elsewhere, the page buttons flip list pages or trigger the main action */
	if (a->screen == SCR_COURSE) course_tap(a, k == EV_KEY_NEXT ? ID_LIST_NEXT : ID_LIST_PREV);
	else if (a->screen == SCR_SUMMARY && k == EV_KEY_NEXT) summary_tap(a, ID_CONTINUE);
	else if (a->screen == SCR_HOME && k == EV_KEY_NEXT) home_tap(a, ID_RESUME);
}

void app_run(App *a)
{
	int pressed_id = 0;
	a->panel.want_full   = true;
	app_refresh(a, REFRESH_FULL);
	while (!a->quit) {
		Event ev;
		int   timeout = paper_timeout(&a->paper);
		if (a->screen == SCR_LESSON && a->run.lab_pending && (timeout < 0 || timeout > 60)) timeout = 60;
		if (!io_wait_event(&ev, timeout)) {
			if (a->screen == SCR_LESSON) labcard_event(a, NULL);
			if (!a->run.lab_held) paper_idle(&a->paper);
			continue;
		}
		if (a->screen == SCR_LESSON && labcard_event(a, &ev)) continue;
		if (paper_event(&a->paper, &ev)) continue;

		switch (ev.type) {
		case EV_PEN_DOWN:
		case EV_TOUCH_DOWN:
			pressed_id = ui_hit_test(&a->ui, ev.x, ev.y);
			if (pressed_id) {
				a->ui.pressed = pressed_id;
				app_refresh(a, REFRESH_FAST); /* instant feedback: the button inverts */
			}
			break;
		case EV_PEN_UP:
		case EV_TOUCH_UP: {
			int id        = pressed_id;
			pressed_id    = 0;
			a->ui.pressed = 0;
			if (id && ev.x >= 0 && ui_hit_test(&a->ui, ev.x, ev.y) == id) tap(a, id);
			if (!a->quit) app_refresh(a, REFRESH_UI);
			break;
		}
		case EV_KEY_NEXT:
		case EV_KEY_PREV:
			key(a, ev.type);
			app_refresh(a, REFRESH_UI);
			break;
		case EV_KEY_POWER:
		case EV_SUSPEND:
			/* the Kobo is going to sleep (or Nickel took the screen): keep
			 * everything safe, and stay ready to come back where we were */
			if (a->screen == SCR_LESSON) lesson_save(a);
			app_save(a);
			break;
		case EV_RESUME:
			a->panel.want_full = true;
			app_refresh(a, REFRESH_FULL);
			break;
		case EV_QUIT: a->quit = true; break;
		default: break;
		}
	}
	if (a->screen == SCR_LESSON) lesson_leave(a);
	app_save(a);
}
