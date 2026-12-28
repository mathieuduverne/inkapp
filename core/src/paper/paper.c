/*
 * paper.c - paper to write on, modelled on the Kobo Advanced Notebook
 * (firmware 4.46) so that it feels the same:
 *
 *   - tools in the toolbar: pen, lasso, eraser, then undo and redo;
 *   - tapping the active pen opens the pen menu: ballpoint, fountain pen,
 *     calligraphy, brush and highlighter, five sizes each, ten pen colours
 *     and five highlighter colours;
 *   - tapping the active eraser opens the eraser menu: whole stroke or
 *     precise, and clear page;
 *   - the stylus: the eraser end erases with the chosen eraser, holding the
 *     button draws with the highlighter, the tip uses the toolbar tool;
 *   - draw a shape and keep the pen still: it snaps to a clean shape;
 *   - scribble over ink to erase it;
 *   - lasso: circle strokes, then drag them, resize them with the corner
 *     handle, or delete them;
 *   - swipe the paper with a finger to change page;
 *   - double-tap handwriting with a finger (or lasso it) to select it, then
 *     tap Formula or Text to turn it into a typeset formula or into text,
 *     with our own recogniser (recog/).
 *
 * The settings are kept in a file, like the notebook keeps them.
 */
#include "paper.h"

#include "../gfx/palette.h"
#include "../ink/shape.h"
#include "../util/util.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TR(en, fr_text) (p->fr ? fr_text : en)
static const char *const PEN_NAMES[2][INK_PEN_COUNT] = {
	{ "Ballpoint", "Fountain pen", "Calligraphy", "Brush", "Highlighter" },
	{ "Stylo à bille", "Stylo plume", "Calligraphie", "Pinceau", "Surligneur" },
};

/* Sizes of the Kobo notebook, at 300 dpi: pens 0.4/0.6/0.8/1.0/1.5 mm,
 * highlighter 2/4/6/8/10 mm. Eraser radius 2.5 mm. */
static const int PEN_SIZES[PEN_SIZE_COUNT] = { 5, 7, 9, 12, 18 };
static const int HL_SIZES[PEN_SIZE_COUNT]  = { 24, 47, 71, 94, 118 };
#define ERASER_RADIUS 30
#define HOLD_MS 600

/* ---- settings --------------------------------------------------------------------- */

static void defaults(PaperSettings *s)
{
	*s = (PaperSettings) { .tool = PAPER_PEN, .pen = INK_BALLPOINT, .size = { 1, 1, 1, 1, 4 }, .color = 0, .hl_color = 0,
		                .erase_mode = ERASE_STROKE };
}

static void tools_load(Paper *p)
{
	PaperSettings *s = &p->set;
	defaults(s);
	char *data = file_read_all(p->file, NULL);
	if (!data) return;
	for (char *line = strtok(data, "\n"); line; line = strtok(NULL, "\n")) {
		int v[5];
		if (sscanf(line, "tool %d", &v[0]) == 1 && v[0] >= 0 && v[0] <= PAPER_ERASER) s->tool = v[0];
		else if (sscanf(line, "pen %d", &v[0]) == 1 && v[0] >= 0 && v[0] < INK_PEN_COUNT) s->pen = v[0];
		else if (sscanf(line, "size %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4]) == 5) {
			for (int i = 0; i < 5; i++)
				if (v[i] >= 0 && v[i] < PEN_SIZE_COUNT) s->size[i] = v[i];
		} else if (sscanf(line, "color %d", &v[0]) == 1 && v[0] >= 0 && v[0] < PEN_COLOR_COUNT) s->color = v[0];
		else if (sscanf(line, "highlight %d", &v[0]) == 1 && v[0] >= 0 && v[0] < HL_COLOR_COUNT) s->hl_color = v[0];
		else if (sscanf(line, "eraser %d", &v[0]) == 1 && (v[0] == ERASE_STROKE || v[0] == ERASE_PRECISE)) s->erase_mode = v[0];
	}
	if (s->tool == PAPER_LASSO) s->tool = PAPER_PEN; /* like the notebook, start with a pen */
	free(data);
}

static void tools_save(Paper *p)
{
	const PaperSettings *s = &p->set;
	char *txt = xasprintf("tool %d\npen %d\nsize %d %d %d %d %d\ncolor %d\nhighlight %d\neraser %d\n", s->tool, s->pen,
	                       s->size[0], s->size[1], s->size[2], s->size[3], s->size[4], s->color, s->hl_color, s->erase_mode);
	file_write_atomic(p->file, txt, strlen(txt));
	free(txt);
}

static int pen_width(Paper *p, int pen)
{
	int i = p->set.size[pen];
	return dp(p->ui, pen == INK_HIGHLIGHTER ? HL_SIZES[i] : PEN_SIZES[i]);
}
static int pen_color(Paper *p, int pen) { return pen == INK_HIGHLIGHTER ? p->set.hl_color : p->set.color; }

/* ---- selection ------------------------------------------------------------------------ */

static void sel_clear(Paper *p)
{
	free(p->sel);
	p->sel  = NULL;
	p->nsel = 0;
	p->drag = 0;
}

/* ---- the paper itself ------------------------------------------------------------------- */

void paper_init(Paper *p, Screen *s, UI *ui, char *settings_file, void (*refresh)(void *host, RefreshMode mode), void *host)
{
	*p = (Paper) { .s = s, .ui = ui, .file = settings_file, .refresh = refresh, .host = host };
	p->layer = canvas_new(s->canvas->w, s->canvas->h);
	tools_load(p);
}

void paper_set_language(Paper *p, const char *code) { p->fr = !strcmp(code, "fr"); }

void paper_follow(Paper *p, const Settings *s)
{
	p->background  = s->v[SET_PAPER];
	p->stylus_seen = s->v[SET_FINGER] == FINGER_NEVER;
	p->no_shapes   = s->v[SET_SHAPES] == SHAPES_OFF;
}

void paper_open(Paper *p, InkDoc *ink)
{
	p->ink         = ink;
	p->layer_valid = false;
	p->menu        = MENU_NONE;
	p->drawing = p->erasing = p->lassoing = p->swiping = p->finger_pending = false;
	p->nloop       = 0;
	p->ink_dirty   = rect_make(0, 0, 0, 0);
	sel_clear(p);
}

void paper_free(Paper *p)
{
	paper_open(p, NULL);
	free(p->loop);
	free(p->file);
	canvas_free(p->layer);
	*p = (Paper) { 0 };
}

/* ---- the paper layer ------------------------------------------------------------------- */

/* Dots or squares 5 mm apart, or lines 8 mm apart, anchored to the writing
 * area so that a part painted again falls in the same place. */
static void draw_background(Paper *p, Rect area)
{
	if (p->background == PAPER_BLANK) return;
	int sp = dp(p->ui, p->background == PAPER_LINES ? 96 : 60), d = p->background == PAPER_DOTS ? MB_MAX(2, dp(p->ui, 3)) : MB_MAX(1, dp(p->ui, 2));
	int x0 = p->area.x + sp / 2, y0 = p->area.y + sp / 2;
	/* the first of each that can show in the area */
	int x = x0 + MB_MAX(0, area.x - d - x0 + sp - 1) / sp * sp;
	for (int y = y0 + MB_MAX(0, area.y - d - y0 + sp - 1) / sp * sp; y - d / 2 < area.y + area.h; y += sp)
		if (p->background != PAPER_DOTS) canvas_fill_rect(p->layer, rect_make(area.x, y - d / 2, area.w, d), GRAY_LIGHT);
		else
			for (int at = x; at - d / 2 < area.x + area.w; at += sp) canvas_fill_rect(p->layer, rect_make(at - d / 2, y - d / 2, d, d), GRAY_LIGHT);
	for (; p->background == PAPER_SQUARES && x - d / 2 < area.x + area.w; x += sp)
		canvas_fill_rect(p->layer, rect_make(x - d / 2, area.y, d, area.h), GRAY_LIGHT);
}

static void layer_paint(Paper *p, Rect area)
{
	Canvas *L = p->layer;
	area      = rect_intersect(area, p->area);
	if (rect_empty(area)) return;
	canvas_set_clip(L, area);
	canvas_fill_rect(L, area, GRAY_WHITE);
	draw_background(p, area);
	ink_render(ink_page(p->ink), L, area);
	canvas_reset_clip(L);
}

void paper_draw(Paper *p, Rect visible)
{
	if (!p->layer_valid) layer_paint(p, p->area);
	p->layer_valid = true;
	p->visible     = visible;
	canvas_copy_rect(p->s->canvas, p->layer, visible);
}

static void ink_flush(Paper *p)
{
	if (rect_empty(p->ink_dirty)) return;
	Rect d = rect_intersect(p->ink_dirty, p->visible);
	/* black pen ink on paper comes out right with the fast waveform; the
	 * lasso loop crosses other ink, which then needs a proper refresh */
	if (p->lassoing) screen_present(p->s, d, REFRESH_FAST);
	else screen_present_ink(p->s, d);
	p->ink_dirty  = rect_make(0, 0, 0, 0);
	p->last_flush = time_ms();
}

/* Repaint part of the paper (after erasing, a shape, a move...). */
static void repaint_area(Paper *p, Rect area)
{
	layer_paint(p, area);
	Rect vis = rect_intersect(area, p->visible);
	canvas_copy_rect(p->s->canvas, p->layer, vis);
	screen_present(p->s, vis, REFRESH_UI);
}

static void draw_point(Paper *p, int x, int y, int pressure)
{
	Rect     d  = ink_stroke_add(p->ink, x, y, pressure);
	InkPage *pg = ink_page(p->ink);
	Stroke  *s  = &pg->strokes[pg->n - 1];
	canvas_set_clip(p->layer, p->area);
	ink_render_last_segment(s, p->layer);
	canvas_reset_clip(p->layer);
	canvas_set_clip(p->s->canvas, p->visible);
	ink_render_last_segment(s, p->s->canvas);
	canvas_reset_clip(p->s->canvas);
	p->ink_dirty = rect_union(p->ink_dirty, d);
}

/* ---- toolbar ------------------------------------------------------------------------------ */

/* A dot of the current pen colour and size in the corner of the pen button. */
static void pen_badge(Paper *p, int x, int y, int s)
{
	UI     *ui  = p->ui;
	int     pen = p->set.pen;
	float   rad = (float) (dp(ui, 7) + p->set.size[pen] * dp(ui, 2));
	float   cx = (float) (x + s - dp(ui, 26)), cy = (float) (y + s - dp(ui, 26));
	canvas_disc(p->s->canvas, cx, cy, rad + dp(ui, 3), GRAY_WHITE);
	uint8_t g = pen == INK_HIGHLIGHTER ? hl_color_gray(p->set.hl_color) : pen_color_gray(p->set.color);
	uint8_t t = pen == INK_HIGHLIGHTER ? hl_color_tint(p->set.hl_color) : pen_color_tint(p->set.color);
	canvas_ink_line(p->s->canvas, cx, cy, cx, cy, 2 * rad, g, t, false);
}

int paper_draw_tools(Paper *p, int x, int y, int s)
{
	UI  *ui = p->ui;
	ui_icon_button(ui, ID_TOOL_PEN, rect_make(x, y, s, s), ICON_PEN, p->set.tool == PAPER_PEN, true);
	pen_badge(p, x, y, s);
	x += s;
	ui_icon_button(ui, ID_TOOL_LASSO, rect_make(x, y, s, s), ICON_LASSO, p->set.tool == PAPER_LASSO, true);
	x += s;
	ui_icon_button(ui, ID_TOOL_ERASER, rect_make(x, y, s, s), ICON_ERASER, p->set.tool == PAPER_ERASER, true);
	x += s;
	ui_icon_button(ui, ID_UNDO, rect_make(x, y, s, s), ICON_UNDO, false, ink_can_undo(p->ink));
	x += s;
	ui_icon_button(ui, ID_REDO, rect_make(x, y, s, s), ICON_REDO, false, ink_can_redo(p->ink));
	return x + s;
}

int paper_draw_pages(Paper *p, int x, int y, int s)
{
	UI  *ui = p->ui;
	int  w = s * 8 / 10, label = s * 9 / 10, at = p->ink->cur + 1, of = p->ink->npages;
	char buf[16];
	snprintf(buf, sizeof buf, "%d/%d", at, of);
	ui_icon_button(ui, ID_PAGE_PREV, rect_make(x, y, w, s), ICON_PREV, false, at > 1);
	draw_text_centered(ui->c, FONT_SANS, dp(ui, FS_SMALL), rect_make(x + w, y, label, s), buf, GRAY_DARK);
	ui_icon_button(ui, at == of ? ID_PAGE_ADD : ID_PAGE_NEXT, rect_make(x + w + label, y, w, s), at == of ? ICON_PLUS : ICON_NEXT, false,
	               at < of || of < INK_MAX_PAGES);
	return x + 2 * w + label;
}

/* ---- menus --------------------------------------------------------------------------------- */

static Rect option_box(Canvas *c, UI *ui, Rect r, bool selected)
{
	canvas_round_rect(c, r, dp(ui, 14), GRAY_WHITE, selected ? dp(ui, 5) : dp(ui, 2), selected ? GRAY_BLACK : GRAY_LIGHT);
	return r;
}

/* A short wavy sample stroke drawn with a pen, as in the notebook's pen menu. */
static void pen_sample(Paper *p, Rect box, int pen, int width, int color)
{
	Stroke   s   = { 0 };
	InkPoint pts[48];
	s.pts   = pts;
	s.pen   = (uint8_t) pen;
	s.color = (uint8_t) color;
	s.width = (uint8_t) MB_MIN(width, box.h / 3);
	for (int i = 0; i < 48; i++) {
		float t = i / 47.0f;
		pts[i]  = (InkPoint) { (int16_t) (box.x + box.w * (0.15f + 0.7f * t)),
			                   (int16_t) (box.y + box.h / 2 + sinf(t * 6.2832f) * box.h * 0.18f),
			                   (uint8_t) (60 + 190 * sinf(t * 3.1416f)) };
	}
	s.n = 48;
	Rect old = p->s->canvas->clip;
	canvas_set_clip(p->s->canvas, rect_inset(box, dp(p->ui, 6)));
	ink_render_stroke(&s, p->s->canvas);
	p->s->canvas->clip = old;
}

static Rect menu_panel(Paper *p, int h)
{
	int  bottom = p->area.y + p->area.h - dp(p->ui, 10);
	int  m      = dp(p->ui, 16);
	return rect_make(m, bottom - h, p->s->canvas->w - 2 * m, h);
}

static void draw_pen_menu(Paper *p)
{
	UI     *ui  = p->ui;
	Canvas *c   = p->s->canvas;
	int     pad = dp(ui, 20), row_label = dp(ui, 44);
	int     h_types = dp(ui, 170), h_sizes = dp(ui, 110), h_colors = dp(ui, 100);
	Rect    m   = menu_panel(p, pad + row_label + h_types + row_label + h_sizes + row_label + h_colors + pad);
	canvas_round_rect(c, m, dp(ui, 24), GRAY_WHITE, dp(ui, 3), GRAY_BLACK);
	ui_hit(ui, ID_MENU_BG, m);
	int pen = p->set.pen, y = m.y + pad, fs = dp(ui, FS_SMALL);
	int inner_w = m.w - 2 * pad;

	/* pens */
	draw_text(c, FONT_SANS_BOLD, fs, (float) (m.x + pad), (float) (y + fs), TR("Pen", "Stylo"), GRAY_DARK);
	y += row_label;
	int gap = dp(ui, 12), bw = (inner_w - 4 * gap) / 5;
	for (int i = 0; i < INK_PEN_COUNT; i++) {
		Rect b = option_box(c, ui, rect_make(m.x + pad + i * (bw + gap), y, bw, h_types), i == pen);
		pen_sample(p, rect_make(b.x, b.y, b.w, b.h - dp(ui, 44)), i, pen_width(p, i), pen_color(p, i));
		char *lab = text_ellipsize(FONT_SANS, fs, PEN_NAMES[p->fr][i], b.w - dp(ui, 12));
		draw_text_centered(c, FONT_SANS, fs, rect_make(b.x, b.y + b.h - dp(ui, 50), b.w, dp(ui, 44)), lab, GRAY_BLACK);
		free(lab);
		ui_hit(ui, ID_PEN_TYPE_BASE + i, b);
	}
	y += h_types;

	/* sizes */
	draw_text(c, FONT_SANS_BOLD, fs, (float) (m.x + pad), (float) (y + fs + dp(ui, 8)), TR("Size", "Taille"), GRAY_DARK);
	y += row_label;
	for (int i = 0; i < PEN_SIZE_COUNT; i++) {
		Rect  b  = option_box(c, ui, rect_make(m.x + pad + i * (bw + gap), y, bw, h_sizes), i == p->set.size[pen]);
		float cx = b.x + b.w / 2.0f, cy = b.y + b.h / 2.0f;
		if (pen == INK_HIGHLIGHTER) {
			float t = (float) MB_MIN(dp(ui, HL_SIZES[i]) * 0.6f, b.h - dp(ui, 24));
			canvas_ink_line(c, cx - b.w * 0.3f, cy, cx + b.w * 0.3f, cy, t, hl_color_gray(p->set.hl_color),
			                hl_color_tint(p->set.hl_color), true);
		} else {
			float d = (float) dp(ui, PEN_SIZES[i]) * 1.6f;
			canvas_ink_line(c, cx, cy, cx, cy, d, pen_color_gray(p->set.color), pen_color_tint(p->set.color), false);
		}
		ui_hit(ui, ID_PEN_SIZE_BASE + i, b);
	}
	y += h_sizes;

	/* colours */
	draw_text(c, FONT_SANS_BOLD, fs, (float) (m.x + pad), (float) (y + fs + dp(ui, 8)), TR("Colour", "Couleur"), GRAY_DARK);
	y += row_label;
	int n   = pen == INK_HIGHLIGHTER ? HL_COLOR_COUNT : PEN_COLOR_COUNT;
	int cur = pen == INK_HIGHLIGHTER ? p->set.hl_color : p->set.color;
	int cw  = inner_w / PEN_COLOR_COUNT;
	for (int i = 0; i < n; i++) {
		Rect  b   = rect_make(m.x + pad + i * cw, y, cw, h_colors);
		float cx  = b.x + b.w / 2.0f, cy = b.y + b.h / 2.0f, rad = dp(ui, 30);
		if (i == cur) canvas_disc(c, cx, cy, rad + dp(ui, 10), GRAY_BLACK), canvas_disc(c, cx, cy, rad + dp(ui, 5), GRAY_WHITE);
		uint8_t g = pen == INK_HIGHLIGHTER ? hl_color_gray(i) : pen_color_gray(i);
		uint8_t t = pen == INK_HIGHLIGHTER ? hl_color_tint(i) : pen_color_tint(i);
		canvas_disc(c, cx, cy, rad + 1, GRAY_MID); /* thin outline so pale colours show on white */
		canvas_ink_line(c, cx, cy, cx, cy, 2 * rad - 2, g, t, false);
		ui_hit(ui, ID_PEN_COLOR_BASE + i, b);
	}
}

static void draw_eraser_menu(Paper *p)
{
	UI     *ui  = p->ui;
	Canvas *c   = p->s->canvas;
	int     pad = dp(ui, 20), fs = dp(ui, FS_SMALL), bh = dp(ui, 130);
	Rect    m   = menu_panel(p, pad + dp(ui, 44) + bh + pad + dp(ui, 96) + pad);
	canvas_round_rect(c, m, dp(ui, 24), GRAY_WHITE, dp(ui, 3), GRAY_BLACK);
	ui_hit(ui, ID_MENU_BG, m);
	int y = m.y + pad;
	draw_text(c, FONT_SANS_BOLD, fs, (float) (m.x + pad), (float) (y + fs), TR("Eraser", "Gomme"), GRAY_DARK);
	y += dp(ui, 44);
	int         gap    = dp(ui, 16), bw = (m.w - 2 * pad - gap) / 2;
	const char *labs[] = { TR("Whole stroke", "Trait entier"), TR("Precise", "Précise") };
	for (int i = 0; i < 2; i++) {
		Rect b = option_box(c, ui, rect_make(m.x + pad + i * (bw + gap), y, bw, bh), p->set.erase_mode == i);
		/* picture: a stroke, either gone entirely or with a gap */
		float y0 = b.y + dp(ui, 40), x0 = b.x + dp(ui, 40), x1 = b.x + b.w - dp(ui, 40);
		if (i == ERASE_STROKE) canvas_dashed_line(c, x0, y0, x1, y0, (float) dp(ui, 5), (float) dp(ui, 10), GRAY_LIGHT);
		else {
			canvas_line(c, x0, y0, x0 + (x1 - x0) * 0.4f, y0, (float) dp(ui, 5), GRAY_BLACK);
			canvas_line(c, x0 + (x1 - x0) * 0.6f, y0, x1, y0, (float) dp(ui, 5), GRAY_BLACK);
		}
		draw_text_centered(c, FONT_SANS, dp(ui, FS_LABEL), rect_make(b.x, b.y + b.h - dp(ui, 66), b.w, dp(ui, 56)), labs[i],
		                   GRAY_BLACK);
		ui_hit(ui, i == ERASE_STROKE ? ID_ERASE_STROKE : ID_ERASE_PRECISE, b);
	}
	y += bh + pad;
	ui_button(ui, ID_CLEAR, rect_make(m.x + pad, y, m.w - 2 * pad, dp(ui, 96)), TR("Clear page", "Effacer la page"), BTN_SECONDARY);
}

static Rect sel_frame(Paper *p) { return rect_inset(p->sel_box, -dp(p->ui, 14)); }
static Rect sel_handle(Paper *p)
{
	Rect f = sel_frame(p);
	int  h = dp(p->ui, 44);
	return rect_make(f.x + f.w - h / 2, f.y + f.h - h / 2, h, h);
}

static void dashed_rect(Canvas *c, Rect f, float w, float dash, uint8_t v)
{
	canvas_dashed_line(c, f.x, f.y, f.x + f.w, f.y, w, dash, v);
	canvas_dashed_line(c, f.x + f.w, f.y, f.x + f.w, f.y + f.h, w, dash, v);
	canvas_dashed_line(c, f.x + f.w, f.y + f.h, f.x, f.y + f.h, w, dash, v);
	canvas_dashed_line(c, f.x, f.y + f.h, f.x, f.y, w, dash, v);
}

static void draw_selection(Paper *p)
{
	UI     *ui = p->ui;
	Canvas *c  = p->s->canvas;
	Rect    f  = sel_frame(p);
	canvas_set_clip(c, p->visible);
	dashed_rect(c, f, (float) dp(ui, 3), (float) dp(ui, 12), GRAY_BLACK);
	Rect hd = sel_handle(p);
	canvas_fill_rect(c, hd, GRAY_BLACK);
	canvas_fill_rect(c, rect_inset(hd, dp(ui, 6)), GRAY_WHITE);
	canvas_reset_clip(c);
	/* actions above the frame (or below when there is no room) */
	int  bw = dp(ui, 200), bh = dp(ui, 84), gap = dp(ui, 12);
	int  by = f.y - bh - gap;
	if (by < p->visible.y) by = MB_MIN(f.y + f.h + gap, p->visible.y + p->visible.h - bh);
	/* convert to a formula or to text, delete, done */
	int  bx = MB_CLAMP(f.x, dp(ui, 10), c->w - 4 * bw - 3 * gap - dp(ui, 10));
	bool any = false;
	InkPage *pg = ink_page(p->ink);
	for (int i = 0; i < p->nsel; i++) any |= pg->strokes[p->sel[i]].pen != INK_TEXT && pg->strokes[p->sel[i]].pen != INK_HIGHLIGHTER;
	ui_button(ui, ID_SEL_FORMULA, rect_make(bx, by, bw, bh), TR("Formula", "Formule"), any ? BTN_SECONDARY : BTN_DISABLED);
	ui_button(ui, ID_SEL_TEXT, rect_make(bx + bw + gap, by, bw, bh), p->reading ? TR("Reading…", "Lecture…") : TR("Text", "Texte"), any && !p->reading ? BTN_SECONDARY : BTN_DISABLED);
	ui_button(ui, ID_SEL_DELETE, rect_make(bx + 2 * (bw + gap), by, bw, bh), TR("Delete", "Supprimer"), BTN_SECONDARY);
	ui_button(ui, ID_SEL_DONE, rect_make(bx + 3 * (bw + gap), by, bw, bh), TR("Done", "OK"), BTN_PRIMARY);
}

void paper_draw_overlay(Paper *p)
{
	if (p->nsel > 0 && !p->drag) draw_selection(p);
	if (p->menu == MENU_PEN) draw_pen_menu(p);
	else if (p->menu == MENU_ERASER) draw_eraser_menu(p);
}

/* ---- converting handwriting ------------------------------------------------------------------ */

/* Can this stroke be converted? (pen ink only: not highlighter, not a formula) */
static bool convertible(const Stroke *s) { return !s->hidden && s->n > 0 && s->pen != INK_HIGHLIGHTER && s->pen != INK_TEXT; }

static RStroke *to_rstrokes(const InkPage *pg, const int *idx, int n, int *out_n)
{
	RStroke *rs = xcalloc((size_t) (n ? n : 1), sizeof(RStroke));
	int      m  = 0;
	for (int i = 0; i < n; i++) {
		const Stroke *s = &pg->strokes[idx[i]];
		if (!convertible(s)) continue;
		RPoint *p = xcalloc((size_t) s->n, sizeof(RPoint));
		for (int k = 0; k < s->n; k++) p[k] = (RPoint){ s->pts[k].x, s->pts[k].y };
		rs[m].pts = p;
		rs[m].n   = s->n;
		m++;
	}
	*out_n = m;
	return rs;
}

void paper_writing_free(RStroke *s, int n)
{
	for (int i = 0; i < n; i++) free((void *) s[i].pts);
	free(s);
}

RStroke *paper_writing(const Paper *p, int *n)
{
	const InkPage *pg  = ink_page(p->ink);
	int           *all = xcalloc((size_t) pg->n + 1, sizeof(int));
	for (int i = 0; i < pg->n; i++) all[i] = i;
	RStroke *s = to_rstrokes(pg, all, pg->n, n);
	free(all);
	return s;
}

static int cmp_int(const void *a, const void *b) { return *(const int *) a - *(const int *) b; }

static bool convert_to_formula(Paper *p, const int *sel, int n)
{
	InkPage *pg = ink_page(p->ink);
	if (n <= 0) return false;
	/* writing order = stroke order */
	int *idx = xcalloc((size_t) n, sizeof(int));
	int  m   = 0;
	for (int i = 0; i < n; i++)
		if (convertible(&pg->strokes[sel[i]])) idx[m++] = sel[i];
	qsort(idx, (size_t) m, sizeof(int), cmp_int);
	int      ns;
	RStroke *rs  = to_rstrokes(pg, idx, m, &ns);
	char    *tex = ns ? recog_expression(rs, ns) : xstrdup("");
	float    ref = recog_ref_height(rs, ns);
	LOG_INFO("convert: %d strokes -> \"%s\"", ns, tex);
	int tw, th;
	if (tex[0] && !ink_text_size(tex, 40, &tw, &th)) {
		/* the line model wrote something the formula engine cannot typeset
		 * (a matrix, a blackboard letter...): use the symbol engine */
		free(tex);
		tex = recog_expression_symbols(rs, ns);
		LOG_INFO("convert: not typeset, symbol engine -> \"%s\"", tex);
	}
	paper_writing_free(rs, ns);
	bool ok = false;
	if (tex[0]) {
		Rect box = { 0, 0, 0, 0 };
		for (int i = 0; i < m; i++) box = rect_union(box, pg->strokes[idx[i]].bbox);
		/* a digit is about 0.7 em: keep the size of the handwriting */
		int  px = MB_CLAMP((int) lroundf(ref / 0.7f), dp(p->ui, 28), dp(p->ui, 140));
		Rect d  = ink_convert(p->ink, idx, m, tex, px, box.x, box.y + box.h / 2);
		ok      = !rect_empty(d);
		if (ok) {
			p->layer_valid = false;
			p->refresh(p->host, REFRESH_UI);
		}
	}
	free(tex);
	free(idx);
	return ok;
}

static bool convert_to_text(Paper *p, const int *sel, int n)
{
	InkPage *pg = ink_page(p->ink);
	if (n <= 0) return false;
	int *idx = xcalloc((size_t) n, sizeof(int));
	int  m   = 0;
	for (int i = 0; i < n; i++)
		if (convertible(&pg->strokes[sel[i]])) idx[m++] = sel[i];
	qsort(idx, (size_t) m, sizeof(int), cmp_int);
	p->reading = true;
	p->refresh(p->host, REFRESH_UI);
	p->reading = false;
	int       ns;
	RStroke  *rs = to_rstrokes(pg, idx, m, &ns);
	RTextLine lines[32];
	int       nl = ns ? recog_text(rs, ns, lines, 32) : 0;
	paper_writing_free(rs, ns);
	bool ok = false;
	for (int l = 0; l < nl; l++) {
		LOG_INFO("convert to text: line %d, %d strokes -> \"%s\"", l + 1, lines[l].nstrokes, lines[l].text);
		if (!lines[l].text[0]) continue;
		int *li  = xcalloc((size_t) lines[l].nstrokes, sizeof(int));
		Rect box = { 0, 0, 0, 0 };
		for (int k = 0; k < lines[l].nstrokes; k++) {
			li[k] = idx[lines[l].strokes[k]];
			box   = rect_union(box, pg->strokes[li[k]].bbox);
		}
		char *tex = xasprintf("\\text{%s}", lines[l].text);
		/* a tall letter is about 0.7 em: keep the size of the handwriting */
		int px = MB_CLAMP((int) lroundf(lines[l].height / 0.7f), dp(p->ui, 28), dp(p->ui, 140));
		ok |= !rect_empty(ink_convert(p->ink, li, lines[l].nstrokes, tex, px, box.x, box.y + box.h / 2));
		free(tex);
		free(li);
	}
	recog_text_free(lines, nl);
	free(idx);
	if (ok) {
		p->layer_valid = false;
		p->refresh(p->host, REFRESH_UI);
	}
	return ok;
}

/* The writing around (x, y): strokes near the point, then everything close
 * to those (on the same line, or just above or below as in a fraction). */
static bool convert_at(Paper *p, int x, int y)
{
	InkPage *pg = ink_page(p->ink);
	int     *all = xcalloc((size_t) (pg->n ? pg->n : 1), sizeof(int));
	int      na  = 0;
	for (int i = 0; i < pg->n; i++)
		if (convertible(&pg->strokes[i])) all[na++] = i;
	int      nrs;
	RStroke *rs  = to_rstrokes(pg, all, na, &nrs);
	float    ref = recog_ref_height(rs, nrs);
	paper_writing_free(rs, nrs);
	bool *in   = xcalloc((size_t) (na ? na : 1), sizeof(bool));
	int   nin  = 0;
	int   near = dp(p->ui, 40);
	for (int i = 0; i < na; i++)
		if (rect_contains(rect_inset(pg->strokes[all[i]].bbox, -near), x, y)) in[i] = true, nin++;
	int gx = (int) (ref * 1.2f) + dp(p->ui, 8), gy = (int) (ref * 0.5f) + dp(p->ui, 4);
	int space = (int) (ref * 2.2f); /* between two words, side by side */
	for (bool grew = nin > 0; grew;) {
		grew = false;
		for (int i = 0; i < na; i++) {
			if (in[i]) continue;
			Rect b      = pg->strokes[all[i]].bbox;
			Rect around = rect_make(b.x - gx, b.y - gy, b.w + 2 * gx, b.h + 2 * gy);
			Rect beside = rect_make(b.x - space, b.y, b.w + 2 * space, b.h);
			for (int j = 0; j < na; j++)
				if (in[j] && (!rect_empty(rect_intersect(around, pg->strokes[all[j]].bbox)) ||
				              !rect_empty(rect_intersect(beside, pg->strokes[all[j]].bbox)))) {
					in[i] = true;
					nin++;
					grew = true;
					break;
				}
		}
	}
	int *sel = xcalloc((size_t) (nin ? nin : 1), sizeof(int));
	int  k   = 0;
	for (int i = 0; i < na; i++)
		if (in[i]) sel[k++] = all[i];
	/* select it: the selection offers Formula and Text */
	sel_clear(p);
	p->sel  = sel;
	p->nsel = k;
	if (k) p->sel_box = ink_selection_bbox(p->ink, p->sel, p->nsel);
	free(in);
	free(all);
	if (k) p->refresh(p->host, REFRESH_UI);
	return k > 0;
}

/* ---- taps ----------------------------------------------------------------------------------- */

static void set_tool(Paper *p, int tool)
{
	if (p->set.tool == tool) {
		/* tapping the active tool opens (or closes) its menu */
		PaperMenu m = tool == PAPER_PEN ? MENU_PEN : tool == PAPER_ERASER ? MENU_ERASER : MENU_NONE;
		p->menu  = p->menu == m ? MENU_NONE : m;
		return;
	}
	p->set.tool = tool;
	p->menu    = MENU_NONE;
	tools_save(p);
}

static bool turn_page(Paper *p, int by)
{
	int to = p->ink->cur + by;
	if (to < 0 || to >= p->ink->npages) return false;
	p->ink->cur    = to;
	p->layer_valid = false;
	return true;
}

bool paper_tap(Paper *p, int id)
{
	bool menu_id = id == ID_MENU_BG || id == ID_ERASE_STROKE || id == ID_ERASE_PRECISE || id == ID_CLEAR ||
	               (id >= ID_PEN_TYPE_BASE && id < ID_PEN_COLOR_BASE + PEN_COLOR_COUNT);
	bool tool_id = id == ID_TOOL_PEN || id == ID_TOOL_ERASER;
	if (p->menu != MENU_NONE && !menu_id && !tool_id) p->menu = MENU_NONE; /* a tap elsewhere closes the menu */
	if (id != ID_SEL_DELETE && id != ID_SEL_DONE && id != ID_SEL_FORMULA && id != ID_SEL_TEXT && p->nsel && id != 0) sel_clear(p);

	switch (id) {
	case ID_TOOL_PEN: set_tool(p, PAPER_PEN); return true;
	case ID_TOOL_LASSO: set_tool(p, PAPER_LASSO); return true;
	case ID_TOOL_ERASER: set_tool(p, PAPER_ERASER); return true;
	case ID_MENU_BG: return true;
	case ID_ERASE_STROKE:
	case ID_ERASE_PRECISE:
		p->set.erase_mode = id == ID_ERASE_STROKE ? ERASE_STROKE : ERASE_PRECISE;
		p->menu          = MENU_NONE;
		tools_save(p);
		return true;
	case ID_CLEAR:
		ink_clear_page(p->ink);
		p->menu        = MENU_NONE;
		p->layer_valid = false;
		return true;
	case ID_UNDO: ink_undo(p->ink); p->layer_valid = false; return true;
	case ID_REDO: ink_redo(p->ink); p->layer_valid = false; return true;
	case ID_PAGE_PREV: turn_page(p, -1); return true;
	case ID_PAGE_NEXT: turn_page(p, 1); return true;
	case ID_PAGE_ADD:
		ink_add_page(p->ink);
		p->ink->dirty  = true;
		p->layer_valid = false;
		return true;
	case ID_SEL_DELETE:
		ink_delete(p->ink, p->sel, p->nsel);
		sel_clear(p);
		p->layer_valid = false;
		return true;
	case ID_SEL_DONE: sel_clear(p); return true;
	case ID_SEL_FORMULA:
	case ID_SEL_TEXT:
		if (id == ID_SEL_TEXT) convert_to_text(p, p->sel, p->nsel);
		else convert_to_formula(p, p->sel, p->nsel);
		sel_clear(p);
		p->layer_valid = false;
		return true;
	default: break;
	}
	if (id >= ID_PEN_TYPE_BASE && id < ID_PEN_TYPE_BASE + INK_PEN_COUNT) {
		p->set.pen = id - ID_PEN_TYPE_BASE;
		tools_save(p);
		return true;
	}
	if (id >= ID_PEN_SIZE_BASE && id < ID_PEN_SIZE_BASE + PEN_SIZE_COUNT) {
		p->set.size[p->set.pen] = id - ID_PEN_SIZE_BASE;
		tools_save(p);
		return true;
	}
	if (id >= ID_PEN_COLOR_BASE && id < ID_PEN_COLOR_BASE + PEN_COLOR_COUNT) {
		if (p->set.pen == INK_HIGHLIGHTER) p->set.hl_color = MB_MIN(id - ID_PEN_COLOR_BASE, HL_COLOR_COUNT - 1);
		else p->set.color = id - ID_PEN_COLOR_BASE;
		tools_save(p);
		return true;
	}
	return false;
}

/* ---- shapes and scribbles ----------------------------------------------------------------------- */

static void hold_reset(Paper *p, int x, int y)
{
	p->hold_x     = x;
	p->hold_y     = y;
	p->hold_since = time_ms();
}

/* Draw a shape, then keep the pen still: the stroke snaps to a clean shape. */
static void check_hold(Paper *p)
{
	if (!p->drawing || p->shaped || p->no_shapes || time_ms() - p->hold_since < HOLD_MS) return;
	InkPage *pg = ink_page(p->ink);
	if (pg->n == 0) return;
	Stroke   *s = &pg->strokes[pg->n - 1];
	InkPoint *pts;
	int       n;
	ShapeKind k = shape_recognize(s->pts, s->n, &pts, &n);
	p->shaped   = true; /* one try per stroke */
	if (k == SHAPE_NONE) return;
	LOG_INFO("shape: %s", shape_name(k));
	ink_flush(p);
	Rect d = ink_stroke_replace(p->ink, pts, n);
	free(pts);
	repaint_area(p, d);
}

/* A scribble: a zigzag that goes back and forth at least four times. */
static bool is_scribble(Paper *p, const Stroke *s)
{
	if (s->n < 16 || s->pen == INK_HIGHLIGHTER) return false;
	Rect b    = s->bbox;
	bool horiz = b.w >= b.h;
	int  step = dp(p->ui, 14), turns = 0, dir = 0, acc = 0;
	float len = 0;
	for (int i = 1; i < s->n; i++) {
		int d = horiz ? s->pts[i].x - s->pts[i - 1].x : s->pts[i].y - s->pts[i - 1].y;
		len += hypotf((float) (s->pts[i].x - s->pts[i - 1].x), (float) (s->pts[i].y - s->pts[i - 1].y));
		acc += d;
		if (abs(acc) >= step) {
			int nd = acc > 0 ? 1 : -1;
			if (dir && nd != dir) turns++;
			dir = nd;
			acc = 0;
		}
	}
	return turns >= 4 && len > 2.5f * (float) MB_MAX(b.w, b.h);
}

/* Scribbling over ink erases what it covers (one undo step). */
static bool scribble_erase(Paper *p)
{
	InkPage *pg = ink_page(p->ink);
	Stroke  *s  = &pg->strokes[pg->n - 1];
	if (!is_scribble(p, s)) return false;
	Rect  area = s->bbox;
	int  *hit  = NULL, nhit = 0;
	for (int i = 0; i < pg->n - 1; i++) {
		const Stroke *t = &pg->strokes[i];
		if (t->hidden) continue;
		Rect in = rect_intersect(t->bbox, area);
		/* covered: most of its box is under the scribble */
		if (!rect_empty(in) && (long) in.w * in.h * 2 >= (long) t->bbox.w * t->bbox.h) {
			hit         = xrealloc(hit, (size_t) (nhit + 1) * sizeof(int));
			hit[nhit++] = i;
		}
	}
	if (!nhit) return false;
	s->hidden = true; /* the scribble itself was never committed */
	Rect d    = rect_union(ink_delete(p->ink, hit, nhit), area);
	free(hit);
	repaint_area(p, d);
	return true;
}

/* ---- pen, finger and lasso input ------------------------------------------------------------------- */

static void stroke_begin(Paper *p, int pen, int x, int y)
{
	ink_stroke_begin_pen(p->ink, pen_width(p, pen), (InkPen) pen, pen_color(p, pen));
	p->drawing = true;
	p->shaped  = false;
	hold_reset(p, x, y);
}

static void loop_add(Paper *p, int x, int y)
{
	if (p->nloop == p->loop_cap) {
		p->loop_cap = p->loop_cap ? p->loop_cap * 2 : 256;
		p->loop     = xrealloc(p->loop, (size_t) p->loop_cap * sizeof(InkPoint));
	}
	p->loop[p->nloop++] = (InkPoint) { (int16_t) x, (int16_t) y, 0 };
}

static Rect loop_bbox(const Paper *p, int pad)
{
	Rect b = { 0, 0, 0, 0 };
	for (int i = 0; i < p->nloop; i++) b = rect_union(b, rect_make(p->loop[i].x - pad, p->loop[i].y - pad, 2 * pad + 1, 2 * pad + 1));
	return b;
}

/* While dragging a selection, show where it will go as a dashed frame. */
static Rect drag_target(Paper *p, int x, int y)
{
	Rect f = sel_frame(p);
	int  dx = x - p->drag_x, dy = y - p->drag_y;
	if (p->drag == 1) return rect_make(f.x + dx, f.y + dy, f.w, f.h);
	float sc = MB_CLAMP((float) (f.w + dx) / (float) MB_MAX(f.w, 1), 0.2f, 5.0f);
	return rect_make(f.x, f.y, (int) (f.w * sc), (int) (f.h * sc));
}

static void drag_preview(Paper *p, int x, int y)
{
	Rect old = rect_inset(p->drag_shown, -dp(p->ui, 4));
	canvas_copy_rect(p->s->canvas, p->layer, rect_intersect(old, p->visible));
	Rect t = drag_target(p, x, y);
	canvas_set_clip(p->s->canvas, p->visible);
	dashed_rect(p->s->canvas, t, (float) dp(p->ui, 3), (float) dp(p->ui, 12), GRAY_BLACK);
	canvas_reset_clip(p->s->canvas);
	p->drag_shown = t;
	screen_present(p->s, rect_intersect(rect_union(old, rect_inset(t, -dp(p->ui, 4))), p->visible), REFRESH_FAST);
}

static void drag_end(Paper *p, int x, int y)
{
	Rect f  = sel_frame(p);
	int  dx = x - p->drag_x, dy = y - p->drag_y;
	Rect old = p->sel_box;
	if (p->drag == 1) ink_transform(p->ink, p->sel, p->nsel, 1.0f, 0, 0, dx, dy);
	else {
		float sc = MB_CLAMP((float) (f.w + dx) / (float) MB_MAX(f.w, 1), 0.2f, 5.0f);
		ink_transform(p->ink, p->sel, p->nsel, sc, p->sel_box.x, p->sel_box.y, 0, 0);
	}
	p->sel_box = ink_selection_bbox(p->ink, p->sel, p->nsel);
	p->drag    = 0;
	layer_paint(p, rect_union(rect_inset(old, -dp(p->ui, 60)), rect_inset(p->drag_shown, -dp(p->ui, 60))));
	p->drag_shown = rect_make(0, 0, 0, 0);
	p->layer_valid = false; /* the frame and buttons move too: full redraw of the screen content */
}

bool paper_busy(const Paper *p) { return p->drawing || p->erasing || p->lassoing || p->drag; }

int paper_timeout(const Paper *p)
{
	if (!rect_empty(p->ink_dirty)) return 30;
	if (p->drawing && !p->shaped && !p->no_shapes) return 100; /* is it a shape? */
	return paper_busy(p) || rect_empty(p->s->ink_debt) ? -1 : 600;
}

void paper_idle(Paper *p)
{
	if (p->ink) {
		ink_flush(p);
		check_hold(p);
	}
	if (!paper_busy(p)) screen_settle(p->s);
}

bool paper_event(Paper *p, const Event *ev)
{
	if (ev->type == EV_PEN_DOWN || ev->type == EV_PEN_MOVE) p->stylus_seen = true;
	if (!p->ink) return false;
	bool pen    = ev->type == EV_PEN_DOWN || ev->type == EV_PEN_MOVE || ev->type == EV_PEN_UP;
	bool finger = ev->type == EV_TOUCH_DOWN || ev->type == EV_TOUCH_MOVE || ev->type == EV_TOUCH_UP;
	if (!pen && !finger) return false;
	/* fingers write only until a stylus has been used (devices without stylus) */
	bool      can_write = pen || !p->stylus_seen;
	EventType down = pen ? EV_PEN_DOWN : EV_TOUCH_DOWN;
	EventType move = pen ? EV_PEN_MOVE : EV_TOUCH_MOVE;
	EventType up   = pen ? EV_PEN_UP : EV_TOUCH_UP;
	int       pres = pen ? ev->pressure : 160;
	bool      busy = paper_busy(p) || p->swiping || p->finger_pending;

	if (ev->type == down) {
		if (!rect_contains(p->visible, ev->x, ev->y) || ui_hit_test(p->ui, ev->x, ev->y)) return false;
		if (p->menu != MENU_NONE) { /* a tap on the paper closes the menu */
			p->menu = MENU_NONE;
			p->refresh(p->host, REFRESH_UI);
			return true;
		}
		p->last_x = ev->x;
		p->last_y = ev->y;
		/* selection: drag it, resize it, or tap elsewhere to drop it */
		if (p->nsel) {
			if (rect_contains(rect_inset(sel_handle(p), -dp(p->ui, 16)), ev->x, ev->y)) p->drag = 2;
			else if (rect_contains(sel_frame(p), ev->x, ev->y)) p->drag = 1;
			if (p->drag) {
				p->drag_x     = ev->x;
				p->drag_y     = ev->y;
				p->drag_shown = sel_frame(p);
				p->refresh(p->host, REFRESH_FAST); /* hide the buttons and handle while dragging */
				return true;
			}
			sel_clear(p);
			p->refresh(p->host, REFRESH_UI);
			return true;
		}
		if (!can_write) { /* a finger once a stylus is in use: maybe a swipe to change page */
			p->swiping = true;
			p->swipe_x = ev->x;
			p->swipe_y = ev->y;
			return true;
		}
		int tool = p->set.tool;
		int pent = p->set.pen;
		if (pen && ev->tool == PEN_ERASER) tool = PAPER_ERASER; /* the eraser end */
		if (pen && ev->tool == PEN_HIGHLIGHTER) tool = PAPER_PEN, pent = INK_HIGHLIGHTER; /* the button */
		if (tool == PAPER_ERASER) {
			p->erasing    = true;
			p->erase_mode = p->set.erase_mode;
			int  rad      = dp(p->ui, ERASER_RADIUS);
			Rect d        = p->erase_mode == ERASE_PRECISE ? ink_erase_precise(p->ink, ev->x, ev->y, ev->x, ev->y, rad)
			                                               : ink_erase_segment(p->ink, ev->x, ev->y, ev->x, ev->y, rad);
			if (!rect_empty(d)) repaint_area(p, d);
		} else if (tool == PAPER_LASSO) {
			p->lassoing = true;
			p->nloop    = 0;
			loop_add(p, ev->x, ev->y);
		} else if (pen) {
			stroke_begin(p, pent, ev->x, ev->y);
			draw_point(p, ev->x, ev->y, pres);
			ink_flush(p);
		} else {
			p->finger_pending = true; /* a finger starts writing only once it moves: taps leave no dots */
		}
		return true;
	}
	if (ev->type == move && p->finger_pending) {
		int dx = ev->x - p->last_x, dy = ev->y - p->last_y;
		if (dx * dx + dy * dy < dp(p->ui, 12) * dp(p->ui, 12)) return true;
		p->finger_pending = false;
		stroke_begin(p, p->set.pen, p->last_x, p->last_y);
		draw_point(p, p->last_x, p->last_y, pres);
	}
	if (ev->type == up && p->finger_pending) {
		p->finger_pending = false;
		return true;
	}
	if (ev->type == move && busy) {
		int x = MB_CLAMP(ev->x, p->visible.x, p->visible.x + p->visible.w - 1);
		int y = MB_CLAMP(ev->y, p->visible.y, p->visible.y + p->visible.h - 1);
		if (p->swiping) return true;
		if (p->drag) {
			if (time_ms() - p->last_flush > 80) {
				drag_preview(p, x, y);
				p->last_flush = time_ms();
			}
			return true;
		}
		if (p->lassoing) {
			loop_add(p, x, y);
			canvas_set_clip(p->s->canvas, p->visible);
			canvas_line(p->s->canvas, p->last_x, p->last_y, x, y, (float) dp(p->ui, 3), GRAY_DARK);
			canvas_reset_clip(p->s->canvas);
			int pad      = dp(p->ui, 4);
			p->ink_dirty = rect_union(p->ink_dirty, rect_make(MB_MIN(x, p->last_x) - pad, MB_MIN(y, p->last_y) - pad,
			                                                  abs(x - p->last_x) + 2 * pad, abs(y - p->last_y) + 2 * pad));
			if (time_ms() - p->last_flush > 25) ink_flush(p);
		} else if (p->erasing) {
			int  rad = dp(p->ui, ERASER_RADIUS);
			Rect d   = p->erase_mode == ERASE_PRECISE ? ink_erase_precise(p->ink, p->last_x, p->last_y, x, y, rad)
			                                          : ink_erase_segment(p->ink, p->last_x, p->last_y, x, y, rad);
			if (!rect_empty(d)) repaint_area(p, d);
		} else if (p->shaped) {
			return true; /* the stroke became a shape: the pen only has to lift now */
		} else {
			int hx = x - p->hold_x, hy = y - p->hold_y, tol = dp(p->ui, 10);
			if (hx * hx + hy * hy > tol * tol) hold_reset(p, x, y);
			int dx = x - p->last_x, dy = y - p->last_y;
			if (dx * dx + dy * dy < 4) { /* skip sub-pixel jitter */
				check_hold(p);
				return true;
			}
			draw_point(p, x, y, pres);
			if (time_ms() - p->last_flush > 25) ink_flush(p);
			check_hold(p);
		}
		p->last_x = x;
		p->last_y = y;
		return true;
	}
	if (ev->type == up && busy) {
		if (p->swiping) {
			p->swiping = false;
			int dx = ev->x - p->swipe_x, dy = ev->y - p->swipe_y;
			int slop = dp(p->ui, 24);
			if (ev->x >= 0 && abs(dx) < slop && abs(dy) < slop) { /* a tap: the second of a double-tap converts */
				int      tx = p->tap_x - p->swipe_x, ty = p->tap_y - p->swipe_y;
				uint32_t now = time_ms();
				if (p->tap_ms && now - p->tap_ms < 500 && tx * tx + ty * ty < dp(p->ui, 60) * dp(p->ui, 60)) {
					p->tap_ms = 0;
					convert_at(p, p->swipe_x, p->swipe_y);
				} else {
					p->tap_ms = now;
					p->tap_x  = p->swipe_x;
					p->tap_y  = p->swipe_y;
				}
				return true;
			}
			if (ev->x >= 0 && abs(dx) > dp(p->ui, 200) && abs(dy) < abs(dx) / 2) {
				/* swipe left = next page, right = previous page, like the notebook */
				if (turn_page(p, dx < 0 ? 1 : -1)) p->refresh(p->host, REFRESH_UI);
			}
			return true;
		}
		if (p->drag) {
			drag_end(p, MB_CLAMP(ev->x, 0, p->s->canvas->w - 1), MB_CLAMP(ev->y, 0, p->s->canvas->h - 1));
			p->refresh(p->host, REFRESH_UI);
			return true;
		}
		if (p->lassoing) {
			p->lassoing = false;
			ink_flush(p);
			free(p->sel);
			p->nsel = ink_select(p->ink, p->loop, p->nloop, &p->sel);
			if (p->nsel) p->sel_box = ink_selection_bbox(p->ink, p->sel, p->nsel);
			repaint_area(p, loop_bbox(p, dp(p->ui, 6)));
			p->refresh(p->host, REFRESH_UI);
			return true;
		}
		if (p->drawing) {
			ink_flush(p);
			p->drawing = false;
			bool erased = !p->shaped && scribble_erase(p);
			if (!erased) {
				ink_stroke_end(p->ink);
				/* The fast black-and-white waveform cannot show gray or colour:
				 * redraw highlighter and coloured strokes with a proper one. */
				InkPage      *pg = ink_page(p->ink);
				const Stroke *s  = &pg->strokes[pg->n - 1];
				if (s->pen == INK_HIGHLIGHTER || pen_color_tint(s->color) || s->color == PEN_COLOR_COUNT - 1)
					screen_present(p->s, rect_intersect(s->bbox, p->visible), REFRESH_UI);
			}
			p->shaped = false;
			p->refresh(p->host, REFRESH_UI); /* the undo button may have become active; colours get their waveform */
		} else {
			ink_erase_end(p->ink);
			p->erasing = false;
			p->refresh(p->host, REFRESH_UI);
		}
		return true;
	}
	return false;
}
