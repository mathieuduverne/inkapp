/*
 * reader.c - write on the paper, and the networks of the core read it, on the
 * Kobo and offline. The pens, the eraser, the lasso, the pages and saving what
 * is written all come from the core.
 */
#include "gfx/math.h"
#include "kit/kit.h"

#include <stdlib.h>

static char *g_text, *g_formula;

static void draw(Kit *k)
{
	UI     *ui  = &k->ui;
	Canvas *c   = k->c;
	int     top = kit_header(k, "Reader"), x = dp(ui, 60), paper = dp(ui, 520), bar = c->h - dp(ui, 140);

	draw_text(c, FONT_SANS, dp(ui, FS_LABEL), x, top + dp(ui, 60), "As text", GRAY_DARK);
	draw_text(c, FONT_SERIF, dp(ui, FS_TITLE), x, top + dp(ui, 130), g_text && *g_text ? g_text : "Write something below", GRAY_BLACK);
	draw_text(c, FONT_SANS, dp(ui, FS_LABEL), x, top + dp(ui, 210), "As a formula", GRAY_DARK);
	MathNode *f = g_formula && *g_formula ? math_parse(g_formula, NULL) : NULL;
	if (f) math_draw(c, f, x, top + dp(ui, 230) + math_layout(f, dp(ui, FS_TITLE), true).asc, GRAY_BLACK);
	math_free(f);

	k->paper.area = rect_make(0, paper, c->w, bar - paper);
	paper_draw(&k->paper, k->paper.area);
	canvas_hline(c, 0, c->w - 1, paper, dp(ui, 3), GRAY_DARK);
	canvas_hline(c, 0, c->w - 1, bar, dp(ui, 2), GRAY_LIGHT);
	int next = paper_draw_tools(&k->paper, dp(ui, 20), bar + dp(ui, 22), dp(ui, 96));
	paper_draw_pages(&k->paper, next + dp(ui, 20), bar + dp(ui, 22), dp(ui, 96));
}

/* The writing changed, and the pen has been up for a moment. */
static void rest(Kit *k)
{
	free(g_text);
	free(g_formula);
	g_text    = kit_read_text(k);
	g_formula = kit_read_formula(k);
	LOG_INFO("read \"%s\" and %s with %s", g_text, g_formula, recog_engine());
}

int main(int argc, char **argv)
{
	return kit_run(argc, argv, &(KitApp) { .name = "reader", .paper = true, .draw = draw, .rest = rest });
}
