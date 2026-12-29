/*
 * playground.c - the scratch paper of Math Lab, with a network looking at it:
 * a place to try the models that run on the Kobo, and one's own.
 *
 *   playground --root DIR --fonts DIR --reading DIR --data DIR
 *              [--settings FILE]               (simulator: --sim SCRIPT ...)
 *
 * The networks at the top: "Paper" is none, Formula and Text are the
 * recognisers of Math Lab (their models are in --reading, the package
 * handwriting). The others are folders, ROOT/models/ID/ for those that come
 * with the app and ROOT/mine/ID/ for the owner's, which no update touches:
 *
 *   model.pte    an ExecuTorch program (core/src/ml/net_et.h)
 *   labels.txt   the names it answers, one per line: English, or English|French
 *   model.txt    KEY=VALUE lines: name, about (name-fr, about-fr); margin and
 *                pen, in pixels of its picture; centre=mass for the middle of
 *                the ink in the middle; paper and ink, the values of a pixel
 *
 * No line of code is needed to add one: docs/playground.md. What the panel
 * shows is computed again a moment after the pen rests. Text takes seconds,
 * so it has a button.
 */
#include "gfx/font.h"
#include "gfx/math.h"
#include "gfx/richtext.h"
#include "paper/paper.h"
#include "platform/io.h"
#include "platform/screen.h"
#include "recog/recog.h"
#include "ui/ui.h"
#include "util/apps.h"
#include "util/settings.h"
#include "util/util.h"
#ifdef INKAPP_EXECUTORCH
#include "ml/net_et.h"
#endif

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define MAX_MODELS 24
#define TOP        5
#define REST_MS    700 /* the pen rests: look at the page */

enum { ID_CLOSE = 1, ID_READ, ID_MORE, ID_MODEL = 100 };
typedef enum { PAPER_ONLY, FORMULA, TEXT, NETWORK } Kind;

typedef struct {
	Kind    kind;
	char   *id, *name, *about;
	char   *dir; /* of a NETWORK */
	RSquare how;
	float   paper, ink;
	long    bytes;
} Model;

typedef struct {
	Screen  s;
	UI      ui;
	Paper   paper;
	bool    fr, quit;
	char   *root, *data, *ink_path;
	Model   models[MAX_MODELS];
	int     nmodels, chosen, first; /* first: of the names shown */
#ifdef INKAPP_EXECUTORCH
	NetEt *net;
#endif
	char **labels;
	int    nlabels;

	/* what the panel shows */
	bool     waiting, unsaved, reading;
	uint32_t since;
	int      page;
	char    *read;      /* a formula, or text */
	char    *trouble;   /* why there is nothing */
	float   *picture;   /* what the network sees */
	int      top[TOP], ntop;
	float    score[TOP];
	float    ms;
} Play;

static const char *tr(const Play *y, const char *en, const char *fr) { return y->fr ? fr : en; }
static Model      *chosen(Play *y) { return &y->models[y->chosen]; }

/* ---- the models ---- */

static float number(const char *text, const char *key, float otherwise)
{
	char *v = app_value(text, key);
	float f = v ? strtof(v, NULL) : otherwise;
	free(v);
	return f;
}

static void add_network(Play *y, const char *dir, const char *id)
{
	char       *folder = path_join(dir, id), *pte = path_join(folder, "model.pte"), *about = path_join(folder, "model.txt");
	struct stat st;
	if (id[0] != '.' && y->nmodels < MAX_MODELS && stat(pte, &st) == 0) {
		char *text = file_read_all(about, NULL), *centre = app_value(text, "centre");
		Model m    = { .kind = NETWORK, .id = xstrdup(id), .dir = xstrdup(folder), .bytes = (long) st.st_size };
		m.name     = app_value_in(text, "name", y->fr);
		m.about    = app_value_in(text, "about", y->fr);
		m.how      = (RSquare) { .margin = number(text, "margin", 2), .pen = number(text, "pen", 2), .by_mass = centre && !strcmp(centre, "mass") };
		m.paper    = number(text, "paper", 0);
		m.ink      = number(text, "ink", 1);
		if (!m.name) m.name = xstrdup(id);
		if (!m.about) m.about = xstrdup("");
		y->models[y->nmodels++] = m;
		free(text);
		free(centre);
	}
	free(folder);
	free(pte);
	free(about);
}

static void add_networks(Play *y, const char *sub)
{
	char           *dir = path_join(y->root, sub);
	struct dirent **e;
	int             n = scandir(dir, &e, NULL, alphasort);
	for (int i = 0; i < n; i++) {
		add_network(y, dir, e[i]->d_name);
		free(e[i]);
	}
	if (n >= 0) free(e);
	free(dir);
}

static void list_models(Play *y)
{
	const char *en[] = { "Paper", "Formula", "Text" }, *fr[] = { "Papier", "Formule", "Texte" };
	const char *what[] = {
		tr(y, "Draw and write. Circle something with the lasso to move it, resize it, or turn it into a formula or text.",
		   "Dessine et écris. Entoure quelque chose au lasso pour le déplacer, l'agrandir, ou en faire une formule ou du texte."),
		tr(y, "Write one formula.", "Écris une formule."),
		tr(y, "Write a few words, then tap Read.", "Écris quelques mots, puis touche Lire."),
	};
	const char *ids[] = { "paper", "formula", "text" };
	for (int i = 0; i < 3; i++)
		y->models[y->nmodels++] = (Model) { .kind = (Kind) i, .id = xstrdup(ids[i]), .name = xstrdup(tr(y, en[i], fr[i])), .about = xstrdup(what[i]) };
	add_networks(y, "models");
	add_networks(y, "mine");
}

/* The names a network answers, in the language of the app. */
static void load_labels(Play *y, const char *dir)
{
	char *path = path_join(dir, "labels.txt"), *text = file_read_all(path, NULL), *save = NULL;
	for (char *l = text ? strtok_r(text, "\r\n", &save) : NULL; l; l = strtok_r(NULL, "\r\n", &save)) {
		char *fr = strchr(l, '|');
		if (fr) *fr++ = 0;
		y->labels               = xrealloc(y->labels, (size_t) (y->nlabels + 1) * sizeof(char *));
		y->labels[y->nlabels++] = xstrdup(y->fr && fr ? fr : l);
	}
	free(text);
	free(path);
}

static void unload(Play *y)
{
#ifdef INKAPP_EXECUTORCH
	net_et_free(y->net);
	y->net = NULL;
#endif
	for (int i = 0; i < y->nlabels; i++) free(y->labels[i]);
	free(y->labels);
	y->labels  = NULL;
	y->nlabels = 0;
}

static void forget(Play *y)
{
	free(y->read);
	free(y->trouble);
	free(y->picture);
	y->read = y->trouble = NULL;
	y->picture = NULL;
	y->ntop    = 0;
	y->ms      = 0;
}

static void choose(Play *y, int i)
{
	unload(y);
	forget(y);
	y->chosen  = i;
	y->waiting = true;
	y->since   = time_ms() - REST_MS; /* now */
	if (chosen(y)->kind == NETWORK) load_labels(y, chosen(y)->dir);
	LOG_INFO("model %s", chosen(y)->id);
}

/* ---- looking at the page ---- */

static void save_pages(Play *y)
{
	if (y->unsaved && ink_save(y->paper.ink, y->ink_path)) y->unsaved = false;
}

static void look_with_network(Play *y, const RStroke *ink, int n)
{
#ifdef INKAPP_EXECUTORCH
	Model *m = chosen(y);
	if (!y->net) {
		save_pages(y); /* nobody has tried this one before, maybe */
		char *pte = path_join(m->dir, "model.pte");
		y->net    = net_et_load(pte);
		free(pte);
	}
	if (!y->net || net_et_outputs(y->net) != y->nlabels) {
		y->trouble = y->net ? xasprintf(tr(y, "It gives %d scores, and labels.txt has %d names.", "Il donne %d scores, et labels.txt a %d noms."),
		                                net_et_outputs(y->net), y->nlabels)
		                    : xstrdup(net_et_error(y->fr));
		LOG_WARN("model %s: %s", m->id, y->trouble);
		return;
	}
	int size = net_et_size(y->net), pixels = size * size, channels = net_et_channels(y->net);
	m->how.size = size;
	y->picture  = recog_square(ink, n, &m->how);
	if (!y->picture) return;
	float *in = xcalloc((size_t) (pixels * channels), sizeof(float)), *out = xcalloc((size_t) y->nlabels, sizeof(float));
	for (int i = 0; i < pixels * channels; i++) in[i] = m->paper + (m->ink - m->paper) * y->picture[i % pixels];
	struct timespec a, b;
	clock_gettime(CLOCK_MONOTONIC, &a);
	bool ok = net_et_run(y->net, in, out);
	clock_gettime(CLOCK_MONOTONIC, &b);
	y->ms = (float) ((double) (b.tv_sec - a.tv_sec) * 1e3 + (double) (b.tv_nsec - a.tv_nsec) / 1e6);
	if (!ok) y->trouble = xstrdup(net_et_error(y->fr));
	for (; ok && y->ntop < TOP && y->ntop < y->nlabels; y->ntop++) {
		int best = 0;
		for (int i = 1; i < y->nlabels; i++)
			if (out[i] > out[best]) best = i;
		y->top[y->ntop]   = best;
		y->score[y->ntop] = out[best];
		out[best]         = -1;
	}
	if (y->ntop) LOG_INFO("model %s: %s %.0f %%, %.2f ms", m->id, y->labels[y->top[0]], (double) y->score[0] * 100, (double) y->ms);
	free(in);
	free(out);
#else
	(void) ink, (void) n;
	y->trouble = xstrdup(tr(y, "This build has no ExecuTorch, which runs these models.", "Cette version n'a pas ExecuTorch, qui fait tourner ces modèles."));
#endif
}

static void look(Play *y)
{
	int      n;
	RStroke *ink = paper_writing(&y->paper, &n);
	Kind     k   = chosen(y)->kind;
	y->waiting   = false;
	forget(y);
	uint32_t start = time_ms();
	if (n && k == FORMULA) y->read = recog_expression(ink, n);
	if (n && k == TEXT) {
		RTextLine line[8];
		int       lines = recog_text(ink, n, line, 8);
		StrBuf    all   = { 0 };
		for (int i = 0; i < lines; i++) sb_appendf(&all, "%s%s", i ? "\n" : "", line[i].text);
		recog_text_free(line, lines);
		y->read = all.data ? all.data : xstrdup("");
	}
	if (n && k == NETWORK) look_with_network(y, ink, n);
	else y->ms = (float) (time_ms() - start);
	if (y->read) LOG_INFO("model %s: \"%s\" with %s, %.0f ms", chosen(y)->id, y->read, recog_engine(), (double) y->ms);
	if (y->read && !y->read[0]) {
		forget(y);
		y->trouble = xstrdup(tr(y, "Nothing I can read.", "Rien que je sache lire."));
	}
	paper_writing_free(ink, n);
}

/* ---- drawing ---- */

static int paragraph(UI *ui, int x, int y, int w, int bottom, int px, const char *src, uint8_t v)
{
	RichText *rt = rich_layout(src, (RichStyle) { .px = px, .width = w }, NULL);
	int       h  = rt ? rich_height(rt) : 0;
	if (rt && y + h <= bottom) rich_draw(ui->c, rt, x, y, v);
	rich_free(rt);
	return y + h;
}

static void draw_names(UI *ui, Play *y, int top)
{
	Canvas *c = ui->c;
	int     left = dp(ui, 40), right = c->w - left, h = dp(ui, 84), gap = dp(ui, 12), px = dp(ui, FS_LABEL), more = dp(ui, 110), x = left, line = 0;
	for (int i = y->first; i < y->nmodels; i++) {
		char *name = text_ellipsize(FONT_SANS_BOLD, px, y->models[i].name, dp(ui, 700));
		int   w    = (int) text_width(FONT_SANS_BOLD, px, name) + dp(ui, 50);
		bool  last = line == 1 && (i + 1 < y->nmodels || y->first);
		if (x > left && x + w > right - (last ? more + gap : 0)) {
			if (line == 1) {
				ui_button(ui, ID_MORE, rect_make(right - more, top + h + gap, more, h), "…", BTN_QUIET);
				free(name);
				return;
			}
			line = 1;
			x    = left;
		}
		ui_button(ui, ID_MODEL + i, rect_make(x, top + line * (h + gap), w, h), name, i == y->chosen ? BTN_PRIMARY : BTN_SECONDARY);
		free(name);
		x += w + gap;
	}
	if (y->first) ui_button(ui, ID_MORE, rect_make(right - more, top + h + gap, more, h), "…", BTN_QUIET);
}

/* The picture as the network gets it, pixel by pixel; a large one is shrunk to fit. */
static void draw_picture(UI *ui, const float *p, int size, int x, int y, int box)
{
	int side = size <= box ? box / size * size : box;
	for (int i = 0; i < side * side; i++) {
		float v = p[i / side * size / side * size + i % side * size / side];
		canvas_fill_rect(ui->c, rect_make(x + i % side, y + i / side, 1, 1), (uint8_t) (255 - 255 * v));
	}
	canvas_stroke_rect(ui->c, rect_make(x - 1, y - 1, side + 2, side + 2), 1, GRAY_MID);
}

static void draw_scores(UI *ui, Play *y, Rect r)
{
	Canvas *c = ui->c;
	int     px = dp(ui, FS_LABEL), row = dp(ui, 52), names = dp(ui, 340), numbers = dp(ui, 110);
	draw_picture(ui, y->picture, chosen(y)->how.size, r.x, r.y, dp(ui, 250));
	r.x += dp(ui, 290), r.w -= dp(ui, 290);
	for (int i = 0; i < y->ntop; i++) {
		int   base = r.y + i * row + dp(ui, 36), full = r.w - names - numbers;
		char *name = text_ellipsize(i ? FONT_SANS : FONT_SANS_BOLD, px, y->labels[y->top[i]], names - dp(ui, 20)), pct[16];
		draw_text(c, i ? FONT_SANS : FONT_SANS_BOLD, px, r.x, base, name, i ? GRAY_DARK : GRAY_BLACK);
		canvas_fill_rect(c, rect_make(r.x + names, base - dp(ui, 26), MB_MAX(dp(ui, 2), (int) ((float) full * y->score[i])), dp(ui, 28)), i ? GRAY_MID : GRAY_BLACK);
		snprintf(pct, sizeof pct, "%.0f %%", (double) y->score[i] * 100);
		draw_text(c, FONT_SANS, px, r.x + r.w - text_width(FONT_SANS, px, pct), base, pct, GRAY_BLACK);
		free(name);
	}
}

static void draw_formula(UI *ui, const char *tex, Rect r)
{
	MathNode *m = math_parse(tex, NULL);
	int       h = r.h - dp(ui, 60);
	for (int px = dp(ui, 90); m && px >= dp(ui, 24); px -= dp(ui, 6)) {
		MathBox b = math_layout(m, px, true);
		if (b.w > r.w || b.asc + b.desc > h) continue;
		math_draw(ui->c, m, r.x + (r.w - b.w) / 2, r.y + (h - b.asc - b.desc) / 2 + b.asc, GRAY_BLACK);
		break;
	}
	math_free(m);
	char *source = text_ellipsize(FONT_SANS, dp(ui, FS_SMALL), tex, r.w);
	draw_text(ui->c, FONT_SANS, dp(ui, FS_SMALL), r.x + (r.w - text_width(FONT_SANS, dp(ui, FS_SMALL), source)) / 2, r.y + r.h - dp(ui, 15), source, GRAY_DARK);
	free(source);
}

/* What ran, how fast, and what it is. */
static char *status(Play *y)
{
	const Model *m = chosen(y);
	if (y->reading) return xstrdup(tr(y, "Reading…", "Lecture…"));
	if (y->ntop) return xasprintf(tr(y, "ExecuTorch, %.1f ms. It sees %d × %d pixels, knows %d names, and weighs %ld kB.",
	                                  "ExecuTorch, %.1f ms. Il voit %d × %d pixels, connaît %d noms et pèse %ld ko."),
	                              (double) y->ms, m->how.size, m->how.size, y->nlabels, m->bytes / 1000);
	if (!y->read) return xstrdup("");
	if (!strcmp(recog_engine(), "symbols"))
		return xasprintf(tr(y, "Symbol by symbol, %.0f ms. The package Handwriting, in Sync, reads better.", "Symbole par symbole, %.0f ms. Le paquet Écriture, dans Synchroniser, lit mieux."), (double) y->ms);
	return xasprintf("%s, %.0f ms", !strcmp(recog_engine(), "C") ? tr(y, "Plain C", "En C") : recog_engine(), (double) y->ms);
}

static void draw_panel(UI *ui, Play *y, Rect r)
{
	const Model *m   = chosen(y);
	Rect         in  = rect_make(r.x + dp(ui, 45), r.y + dp(ui, 20), r.w - dp(ui, 90), r.h - dp(ui, 85));
	char        *say = status(y);
	if (y->ntop) draw_scores(ui, y, in);
	else if (y->read && m->kind == FORMULA) draw_formula(ui, y->read, in);
	else if (y->read) {
		int   at   = in.y;
		char *copy = xstrdup(y->read), *save = NULL;
		for (char *l = strtok_r(copy, "\n", &save); l; l = strtok_r(NULL, "\n", &save), at += dp(ui, 56)) {
			char *fit = text_ellipsize(FONT_SERIF, dp(ui, FS_HEADING), l, in.w);
			if (at + dp(ui, 50) <= in.y + in.h) draw_text(ui->c, FONT_SERIF, dp(ui, FS_HEADING), in.x, at + dp(ui, 42), fit, GRAY_BLACK);
			free(fit);
		}
		free(copy);
	} else paragraph(ui, in.x, in.y, in.w, in.y + in.h, dp(ui, FS_BODY), y->trouble ? y->trouble : m->about, y->trouble ? GRAY_BLACK : GRAY_DARK);
	draw_text(ui->c, FONT_SANS, dp(ui, FS_SMALL), in.x, r.y + r.h - dp(ui, 25), say, GRAY_DARK);
	free(say);
	canvas_hline(ui->c, 0, ui->c->w, r.y + r.h - 1, dp(ui, 3), GRAY_DARK);
}

static void render(Play *y)
{
	UI     *ui = &y->ui;
	Canvas *c  = y->s.canvas;
	int     W = c->w, H = c->h, bar = dp(ui, 140), names = dp(ui, 140), panel = dp(ui, 340), paper = dp(ui, 680), s = dp(ui, 96);
	ui_begin(ui);
	canvas_reset_clip(c);
	canvas_clear(c, GRAY_WHITE);
	draw_text(c, FONT_SERIF_BOLD, dp(ui, FS_TITLE), dp(ui, 45), dp(ui, 88), tr(y, "Playground", "Terrain de jeu"), GRAY_BLACK);
	ui_icon_button(ui, ID_CLOSE, rect_make(W - dp(ui, 120), dp(ui, 10), dp(ui, 110), dp(ui, 110)), ICON_CLOSE, false, true);
	draw_names(ui, y, names);

	y->paper.area = rect_make(0, paper, W, H - bar - paper);
	paper_draw(&y->paper, y->paper.area);
	draw_panel(ui, y, rect_make(0, panel, W, paper - panel));

	int top = H - bar, at = top + (bar - s) / 2;
	canvas_hline(c, 0, W, top, dp(ui, 2), GRAY_LIGHT);
	int x = paper_draw_tools(&y->paper, dp(ui, 8), at, s) + dp(ui, 8);
	x     = paper_draw_pages(&y->paper, x, at, s);
	Rect b = rect_make(W - dp(ui, 250), at, dp(ui, 230), s);
	ui_button(ui, ID_CLEAR, b, tr(y, "Clear", "Effacer"), BTN_SECONDARY);
	b.x -= dp(ui, 246);
	if (chosen(y)->kind == TEXT) ui_button(ui, ID_READ, b, tr(y, "Read", "Lire"), y->waiting ? BTN_PRIMARY : BTN_DISABLED);
	paper_draw_overlay(&y->paper);
}

static void refresh(void *host, RefreshMode mode)
{
	Play *y = host;
	render(y);
	screen_update(&y->s, mode);
}

/* ---- the loop ---- */

static void save(Play *y)
{
	char *path = path_join(y->data, "settings.txt"), *text = xasprintf("model %s\n", chosen(y)->id);
	file_write_atomic(path, text, strlen(text));
	free(path);
	free(text);
	save_pages(y);
}

static void choose_last(Play *y)
{
	char *path = path_join(y->data, "settings.txt"), *text = file_read_all(path, NULL), id[128] = "";
	if (text) sscanf(text, "model %127s", id);
	int at = 0;
	for (int i = 0; i < y->nmodels; i++)
		if (!strcmp(y->models[i].id, id)) at = i;
	choose(y, at);
	free(path);
	free(text);
}

static void read_text(Play *y)
{
	y->reading = true;
	refresh(y, REFRESH_UI);
	y->reading = false;
	look(y);
}

static void tap(Play *y, int id)
{
	if (paper_tap(&y->paper, id)) return;
	if (id == ID_CLOSE) y->quit = true;
	else if (id == ID_READ) read_text(y);
	else if (id == ID_MORE) {
		int shown = 0;
		for (int i = 0; i < y->ui.nhits; i++) shown += y->ui.hits[i].id >= ID_MODEL && y->ui.hits[i].id < ID_MODEL + MAX_MODELS;
		y->first = y->first + shown < y->nmodels ? y->first + shown : 0;
	} else if (id >= ID_MODEL && id < ID_MODEL + y->nmodels) choose(y, id - ID_MODEL);
}

/* The page is not what was looked at any more. */
static void notice(Play *y)
{
	InkDoc *ink = y->paper.ink;
	if (!ink->dirty && ink->cur == y->page) return;
	y->unsaved |= ink->dirty;
	ink->dirty = false;
	if (ink->cur != y->page) forget(y);
	y->page    = ink->cur;
	if (chosen(y)->kind == TEXT && !y->waiting) {
		y->waiting = true;
		refresh(y, REFRESH_UI); /* the button */
	}
	y->waiting = true;
	y->since   = time_ms();
}

static void run(Play *y)
{
	int pressed = 0;
	refresh(y, REFRESH_FULL);
	while (!y->quit) {
		Event ev;
		int   timeout = paper_timeout(&y->paper), left = -1;
		if (y->waiting && chosen(y)->kind != TEXT && !paper_busy(&y->paper)) {
			left = MB_MAX(0, REST_MS - (int) (time_ms() - y->since));
			if (!left) {
				look(y);
				refresh(y, REFRESH_UI);
				continue;
			}
		}
		if (left >= 0 && (timeout < 0 || left < timeout)) timeout = left;
		if (!io_wait_event(&ev, timeout)) {
			if (timeout != left) paper_idle(&y->paper);
			continue;
		}
		if (paper_event(&y->paper, &ev)) {
			notice(y);
			continue;
		}
		switch (ev.type) {
		case EV_PEN_DOWN:
		case EV_TOUCH_DOWN:
			pressed = y->ui.pressed = ui_hit_test(&y->ui, ev.x, ev.y);
			if (pressed) refresh(y, REFRESH_FAST);
			break;
		case EV_PEN_UP:
		case EV_TOUCH_UP: {
			int id        = pressed;
			pressed       = y->ui.pressed = 0;
			if (id && ev.x >= 0 && ui_hit_test(&y->ui, ev.x, ev.y) == id) tap(y, id);
			notice(y);
			if (!y->quit) refresh(y, REFRESH_UI);
			break;
		}
		case EV_KEY_POWER:
		case EV_SUSPEND: save(y); break;
		case EV_RESUME:
			screen_invalidate(&y->s);
			refresh(y, REFRESH_FULL);
			break;
		case EV_QUIT: y->quit = true; break;
		default: break;
		}
	}
	save(y);
}

int main(int argc, char **argv)
{
	Play        y = { 0 };
	const char *fonts = NULL, *reading = NULL, *settings = NULL;
	for (int i = 1; i + 1 < argc; i++) {
		if (!strcmp(argv[i], "--root")) y.root = argv[++i];
		else if (!strcmp(argv[i], "--fonts")) fonts = argv[++i];
		else if (!strcmp(argv[i], "--reading")) reading = argv[++i];
		else if (!strcmp(argv[i], "--data")) y.data = argv[++i];
		else if (!strcmp(argv[i], "--settings")) settings = argv[++i];
	}
	if (!y.root || !fonts || !y.data) {
		fputs("usage: playground --root DIR --fonts DIR --data DIR [--reading DIR] [--settings FILE]\n", stderr);
		return 2;
	}
	dir_ensure(y.data);
	char *log = path_join(y.data, "playground.log");
	log_set_name("playground");
	log_open_file(log);
	free(log);
	Settings set;
	settings_load(&set, settings);
	const char *lang = settings_lang(&set, SET_LANG, NULL);
	y.fr             = !strcmp(lang, "fr");
	PlatformInfo info;
	if (!fonts_init(fonts) || !platform_init(argc, argv, &info)) return 1;
	if (reading) recog_load_models(reading);
	char *kept = path_join(y.data, "readings.txt");
	recog_keep(kept);
	free(kept);
	recog_set_language(settings_lang(&set, SET_LANG_WRITING, lang));
	screen_init(&y.s, &info);
	y.ui.c   = y.s.canvas;
	y.ui.dpi = info.dpi;
	y.ink_path  = path_join(y.data, "page.ink");
	InkDoc *ink = ink_load(y.ink_path);
	paper_init(&y.paper, &y.s, &y.ui, path_join(y.data, "notebook.txt"), refresh, &y);
	paper_set_language(&y.paper, lang);
	paper_follow(&y.paper, &set);
	settings_free(&set);
	paper_open(&y.paper, ink ? ink : ink_new());
	y.page = y.paper.ink->cur;
	list_models(&y);
	choose_last(&y);
	LOG_INFO("started: %d models", y.nmodels);
	run(&y);

	platform_shutdown();
	unload(&y);
	forget(&y);
	for (int i = 0; i < y.nmodels; i++) free(y.models[i].id), free(y.models[i].name), free(y.models[i].about), free(y.models[i].dir);
	recog_unload_models();
	ink_free(y.paper.ink);
	paper_free(&y.paper);
	screen_free(&y.s);
	fonts_shutdown();
	free(y.ink_path);
	return 0;
}
