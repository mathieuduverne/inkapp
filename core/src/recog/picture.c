/*
 * picture.c - turns ink into the pictures that networks look at: a line of
 * writing for the readers (ml/line_et.h), a square for a network that names
 * what is drawn (ml/net_et.h).
 */
#include "recog.h"

#include "../util/util.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The readers learnt from scans and photos: the pen gets the width of a
 * ballpoint next to the writing, whatever it is on the page. */
#define PEN    0.038f /* for writing 1 high */
#define MARGIN 0.16f  /* paper left and right, same unit */

static float to_segment(float x, float y, RPoint a, RPoint b)
{
	float dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy;
	float u = l > 0 ? ((x - a.x) * dx + (y - a.y) * dy) / l : 0;
	u = u < 0 ? 0 : u > 1 ? 1 : u;
	return hypotf(x - a.x - u * dx, y - a.y - u * dy);
}

/* The corners of the ink; false without any. */
static bool bounds(const RStroke *s, int ns, float *x0, float *y0, float *x1, float *y1)
{
	*x0 = *y0 = INFINITY, *x1 = *y1 = -INFINITY;
	for (int i = 0; i < ns; i++)
		for (int k = 0; k < s[i].n; k++) {
			*x0 = fminf(*x0, s[i].pts[k].x), *x1 = fmaxf(*x1, s[i].pts[k].x);
			*y0 = fminf(*y0, s[i].pts[k].y), *y1 = fmaxf(*y1, s[i].pts[k].y);
		}
	return *x1 >= *x0;
}

/* A point (x, y) of the ink goes to ((x + ox) * zx, (y + oy) * zy); r: half the width of the pen, in pixels. */
static void draw(float *p, int W, int H, const RStroke *s, int ns, float ox, float oy, float zx, float zy, float r)
{
	for (int i = 0; i < ns; i++)
		for (int k = 0; k < s[i].n; k++) {
			const RPoint *q = &s[i].pts[k], *o = k ? q - 1 : q;
			RPoint        a = { (o->x + ox) * zx, (o->y + oy) * zy }, b = { (q->x + ox) * zx, (q->y + oy) * zy };
			int           xa = (int) floorf(fminf(a.x, b.x) - r) - 1, xb = (int) ceilf(fmaxf(a.x, b.x) + r) + 1;
			int           ya = (int) floorf(fminf(a.y, b.y) - r) - 1, yb = (int) ceilf(fmaxf(a.y, b.y) + r) + 1;
			for (int y = ya < 0 ? 0 : ya; y <= yb && y < H; y++)
				for (int x = xa < 0 ? 0 : xa; x <= xb && x < W; x++) {
					float in = r + 0.5f - to_segment((float) x + 0.5f, (float) y + 0.5f, a, b);
					float *v = &p[y * W + x];
					*v       = fmaxf(*v, in > 1 ? 1 : in < 0 ? 0 : in);
				}
		}
}

float *recog_square(const RStroke *s, int ns, const RSquare *how)
{
	float x0, y0, x1, y1, n = (float) how->size;
	if (!bounds(s, ns, &x0, &y0, &x1, &y1)) return NULL;
	float side = fmaxf(fmaxf(x1 - x0, y1 - y0), 1e-3f), z = fmaxf(n - 2 * how->margin - how->pen, 1) / side;
	float ox = n / 2 / z - (x0 + x1) / 2, oy = n / 2 / z - (y0 + y1) / 2;
	float *p = xcalloc((size_t) how->size * (size_t) how->size, sizeof(float));
	draw(p, how->size, how->size, s, ns, ox, oy, z, z, how->pen / 2);
	if (!how->by_mass) return p;
	/* once more, with the middle of the ink in the middle */
	float sum = 0, mx = 0, my = 0;
	for (int y = 0; y < how->size; y++)
		for (int x = 0; x < how->size; x++) {
			float v = p[y * how->size + x];
			sum += v, mx += v * ((float) x + 0.5f), my += v * ((float) y + 0.5f);
		}
	if (sum <= 0) return p;
	memset(p, 0, (size_t) how->size * (size_t) how->size * sizeof(float));
	draw(p, how->size, how->size, s, ns, ox + (n / 2 - mx / sum) / z, oy + (n / 2 - my / sum) / z, z, z, how->pen / 2);
	return p;
}

float *recog_picture(const RStroke *s, int ns, const RFrame *f, int *width)
{
	float x0, y0, x1, y1;
	*width = 0;
	if (!bounds(s, ns, &x0, &y0, &x1, &y1)) return NULL;
	/* a lone dash is not stretched to the height of a line */
	float tall = fmaxf(fmaxf(y1 - y0, 0.04f * (x1 - x0)), 1e-3f), pen = PEN * tall;
	y0 = (y0 + y1 - tall) / 2;
	float high = tall + pen, zy = f->height / (high * (1 + 2 * f->margin)), zx = zy * f->stretch;
	float ox = MARGIN * high + pen / 2, oy = f->margin * high + pen / 2;
	float wide = x1 - x0 + 2 * ox;
	int   room = f->max_width - f->grey;
	if (wide * zx > (float) room) zx = (float) room / wide;
	int ink = (int) lroundf(wide * zx), W = (ink + f->grey + 7) / 8 * 8, H = f->height;
	if (ink < 24) ink = 24;
	if (W < 32) W = 32;
	float *p = xcalloc((size_t) W * (size_t) H, sizeof(float));
	draw(p, W, H, s, ns, ox - x0, oy - y0, zx, zy, pen * zy / 2);
	if (f->grey)
		for (int y = 0; y < H; y++)
			for (int x = ink; x < W; x++) p[y * W + x] = 0.5f;
	*width = W;
	return p;
}
