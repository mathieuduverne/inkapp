/* app.c - the drawing and the word lists of the app (core/src/recog/) for app.py,
 * so that training sees exactly what the Kobo sees. Built as a shared library by app.py. */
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

/* What the app makes of the answers of the reader, with what the network that follows the pen (seq_load, or NULL) says
 * of the strokes; malloc'ed. */
char *reader_words(const char *const *tok, int V, const float *lp, int t, const SeqModel *pen, const float *xy, const int *n, int ns,
                   const Lexicon *lx, Phrases *const ph[2])
{
	RStroke *s    = strokes_of(xy, n, ns);
	char    *text = agree(tok, V, lp, t, pen, s, ns, lx, ph, ",.");
	free(s);
	return text;
}
