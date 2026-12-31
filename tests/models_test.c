/* models_test.c - the recognition models as the Kobo runs them. Built with
 * ML=executorch, for qemu-arm in CI; it is not in the packages.
 *
 *   models-test MODELS_DIR                   the .pte programs must compute what the C networks do
 *   models-test MODELS_DIR LANG LINES.bin    reads handwritten lines: "truth<TAB>read<TAB>milliseconds"
 *
 * LINES.bin: see tools/seqrec/eval_seq.c. */
#include "recog/recog.h"
#include "recog/seq.h"
#include "util/util.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned g_seed = 1;
static float    rnd(void) { return (float) ((g_seed = g_seed * 1103515245u + 12345u) >> 8 & 0xffff) / 65536.0f; }

/* Both backends on made-up ink of several lengths: same scores, same text. */
static int compare(const char *dir, const char *name)
{
	char *path = xasprintf("%s/%s.seq", dir, name);
	setenv("INKAPP_ML", "c", 1);
	SeqModel *c = seq_load(path);
	unsetenv("INKAPP_ML");
	SeqModel *e = seq_load(path);
	free(path);
	if (!c || !e) return 1;
	static const int LENGTHS[] = { 3, 64, 129, 512 };
	int              bad       = 0;
	for (size_t i = 0; i < sizeof LENGTHS / sizeof LENGTHS[0]; i++) {
		int    n = LENGTHS[i], tc, te;
		float *f = xcalloc((size_t) n * 4, sizeof(float)), y = 0, d = 0;
		for (int j = 0; j < n; j++) {
			f[j * 4]     = (rnd() - 0.5f) * 0.4f;
			f[j * 4 + 1] = (rnd() - 0.5f) * 0.4f;
			f[j * 4 + 2] = j == 0 || rnd() < 0.05f;
			f[j * 4 + 3] = y += f[j * 4 + 1] * 0.3f;
		}
		float *lc = seq_run(c, f, n, &tc), *le = seq_run(e, f, n, &te);
		for (int j = 0; j < tc * seq_vocab(c) && tc == te; j++) d = fmaxf(d, fabsf(lc[j] - le[j]));
		char *sc = seq_is_text(c) ? seq_decode_text(c, lc, tc, NULL) : seq_decode_latex(c, lc, tc, NULL);
		char *se = seq_is_text(e) ? seq_decode_text(e, le, te, NULL) : seq_decode_latex(e, le, te, NULL);
		bool  ok = tc == te && d < 1e-3f && !strcmp(sc, se);
		printf("%s, %d points: largest difference %.1e%s\n", name, n, d, ok ? "" : "  NOT THE SAME");
		bad += !ok;
		free(lc), free(le), free(sc), free(se), free(f);
	}
	seq_free(c), seq_free(e);
	return bad;
}

static bool rd(FILE *f, void *p, size_t n) { return fread(p, 1, n, f) == n; }

static int read_lines(const char *dir, const char *lang, const char *file)
{
	recog_set_language(lang);
	FILE *f = fopen(file, "rb");
	if (!f || !recog_load_models(dir)) return 1;
	int len, ns;
	while (rd(f, &len, 4)) {
		char *want = xcalloc((size_t) len + 1, 1);
		if (!rd(f, want, (size_t) len) || !rd(f, &ns, 4)) return 1;
		RStroke *s = xcalloc((size_t) ns + 1, sizeof(RStroke));
		for (int i = 0; i < ns; i++) {
			if (!rd(f, &s[i].n, 4)) return 1;
			RPoint *p = xcalloc((size_t) s[i].n + 1, sizeof(RPoint));
			if (!rd(f, p, sizeof(RPoint) * (size_t) s[i].n)) return 1;
			s[i].pts = p;
		}
		RTextLine l[8];
		uint32_t  t0 = time_ms();
		int       n  = recog_text(s, ns, l, 8);
		printf("%s\t", want);
		for (int i = 0; i < n; i++) printf("%s%s", i ? " / " : "", l[i].text);
		printf("\t%u\n", time_ms() - t0);
		recog_text_free(l, n);
		for (int i = 0; i < ns; i++) free((void *) s[i].pts);
		free(s);
		free(want);
	}
	fclose(f);
	recog_unload_models();
	return 0;
}

int main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc == 4) return read_lines(argv[1], argv[2], argv[3]);
	if (argc != 2) return 2;
	int bad = compare(argv[1], "math") + compare(argv[1], "text");
	/* a run that fails goes to the C network: equal results prove nothing then */
	if (seq_et_fallbacks()) printf("ExecuTorch failed %d time(s)\n", seq_et_fallbacks());
	return bad || seq_et_fallbacks() ? 1 : 0;
}
