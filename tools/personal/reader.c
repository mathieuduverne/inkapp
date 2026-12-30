/* reader.c - the drawing, stroke order and word lists of the app (core/src/recog/) for tools/personal/train.py,
 * so that training sees exactly what the Kobo sees. Built as a shared library by train.py. */
#include "../../core/src/recog/lines.c"

/* xy: the points of all strokes one after the other, n: how many in each of the ns strokes */
static RStroke *strokes_of(const float *xy, const int *n, int ns)
{
	RStroke      *s = xcalloc((size_t) ns + 1, sizeof(RStroke));
	const RPoint *p = (const RPoint *) xy;
	for (int i = 0; i < ns; p += n[i++]) s[i] = (RStroke) { .pts = p, .n = n[i] };
	return s;
}

float *reader_picture(const float *xy, const int *n, int ns, const int *shape, int *width)
{
	RStroke *s = strokes_of(xy, n, ns);
	RFrame   f = { shape[0], shape[1], shape[2], (float) shape[3] / 100, (float) shape[4] / 100 };
	float   *p = recog_picture(s, ns, &f, width);
	free(s);
	return p;
}

/* The strokes as the formula model gets them, into out and nout, as large as xy and n. */
void reader_order(const float *xy, const int *n, int ns, float *out, int *nout)
{
	RStroke *s = strokes_of(xy, n, ns), *way = usual_direction(s, ns), *o = reading_order(way, ns);
	for (int i = 0; i < ns; i++) {
		nout[i] = o[i].n;
		memcpy(out, o[i].pts, sizeof(RPoint) * (size_t) o[i].n);
		out += 2 * o[i].n;
	}
	for (int i = 0; i < ns; i++) free((void *) way[i].pts);
	free(way), free(o), free(s);
}

/* What the app makes of the answers of the reader; malloc'ed. */
char *reader_words(const char *const *tok, int V, const float *lp, int t, const Lexicon *lx, Phrases *const ph[2])
{
	return ctc_agree(tok, V, &(CtcScores) { lp, t }, 1, lx, ph, ",.");
}
