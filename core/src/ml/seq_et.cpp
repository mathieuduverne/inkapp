/* seq_et.cpp - see seq_et.h. The program is the network in pieces of S steps
 * (tools/executorch/convert_seq.py, which has this same loop in drive()):
 * "front", the convolutions; "layer0", "layer1"..., the two directions of a
 * layer and the states they hand to the next piece; "out", the scores. */
#include "seq_et.h"

#include <executorch/extension/module/module.h>
#include <executorch/extension/tensor/tensor.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

using executorch::aten::ScalarType;
using executorch::extension::from_blob;
using executorch::extension::Module;
using executorch::runtime::Error;
using executorch::runtime::EValue;

/* Why the last call failed, for the app's log (one program at a time). */
static char g_err[160];

static const char *err_name(Error e)
{
	switch (e) {
	case Error::Ok: return "Ok";
	case Error::Internal: return "Internal";
	case Error::InvalidState: return "InvalidState";
	case Error::NotSupported: return "NotSupported";
	case Error::NotImplemented: return "NotImplemented";
	case Error::InvalidArgument: return "InvalidArgument";
	case Error::InvalidType: return "InvalidType";
	case Error::OperatorMissing: return "OperatorMissing";
	case Error::NotFound: return "NotFound";
	case Error::MemoryAllocationFailed: return "MemoryAllocationFailed";
	case Error::AccessFailed: return "AccessFailed";
	case Error::InvalidProgram: return "InvalidProgram";
	case Error::InvalidExternalData: return "InvalidExternalData";
	case Error::OutOfResources: return "OutOfResources";
	case Error::DelegateInvalidCompatibility: return "DelegateInvalidCompatibility";
	case Error::DelegateMemoryAllocationFailed: return "DelegateMemoryAllocationFailed";
	case Error::DelegateInvalidHandle: return "DelegateInvalidHandle";
	default: return "?";
	}
}

static void set_err(const char *what, Error e)
{
	std::snprintf(g_err, sizeof g_err, "%s: error 0x%02x %s", what, (unsigned) e, err_name(e));
}

extern "C" const char *seq_et_error(void) { return g_err; }

struct SeqEt {
	Module mod;
	int    steps = 0, wide = 0, nfeat = 0, c2 = 0, hidden = 0, layers = 0, vocab = 0;
	/* INKAPP_ET_LOAD=file reads the program into memory instead of mapping
	 * it (a diagnostic for devices where the mapped program fails). */
	explicit SeqEt(const char *p) : mod(p, load_mode()) {}
	static Module::LoadMode load_mode()
	{
		const char *m = std::getenv("INKAPP_ET_LOAD");
		return m && !std::strcmp(m, "file") ? Module::LoadMode::File : Module::LoadMode::Mmap;
	}
	/* Size `dim` of an input or output of a method, 0 if there is none. */
	int size(const std::string &method, bool input, size_t i, size_t dim)
	{
		auto meta = mod.method_meta(method);
		if (!meta.ok()) return 0;
		auto t = input ? meta->input_tensor_meta(i) : meta->output_tensor_meta(i);
		return t.ok() && dim < t->sizes().size() ? (int) t->sizes()[dim] : 0;
	}
};

extern "C" SeqEt *seq_et_load(const char *path)
{
	auto *e = new (std::nothrow) SeqEt(path);
	if (!e) return nullptr;
	auto names = e->mod.method_names();
	if (!names.ok()) {
		set_err("reading the program", names.error());
		delete e;
		return nullptr;
	}
	while (names->count("layer" + std::to_string(e->layers))) e->layers++;
	if (names->count("front") && names->count("out") && e->layers) {
		e->nfeat  = e->size("front", true, 0, 2);
		e->steps  = e->size("front", false, 0, 0);
		e->c2     = e->size("front", false, 0, 1);
		e->hidden = e->size("layer0", true, 2, 1);
		e->vocab  = e->size("out", false, 0, 1);
		/* a convolution sees `wide` points, 3 or 5 */
		e->wide = (e->size("front", true, 0, 1) - 2 * e->steps + 3) / 2;
	}
	if (e->steps && e->nfeat && e->c2 && e->hidden && e->vocab && (e->wide == 3 || e->wide == 5)) return e;
	std::snprintf(g_err, sizeof g_err, "not a line network in pieces (convert_seq.py)");
	delete e;
	return nullptr;
}

extern "C" void seq_et_free(SeqEt *e) { delete e; }

/* Runs one method and copies its outputs, each of size[i] numbers, to to[i]. */
static bool run(SeqEt *e, const std::string &method, const std::vector<EValue> &in, float *const *to, const size_t *size, size_t nout)
{
	auto r = e->mod.execute(method, in);
	if (!r.ok()) {
		set_err(("running " + method).c_str(), r.error());
		return false;
	}
	for (size_t i = 0; i < nout; i++) {
		if (i >= r->size() || !(*r)[i].isTensor() || (size_t) (*r)[i].toTensor().numel() != size[i]) {
			std::snprintf(g_err, sizeof g_err, "%s: output %d is not what was expected", method.c_str(), (int) i);
			return false;
		}
		std::memcpy(to[i], (*r)[i].toTensor().const_data_ptr<float>(), sizeof(float) * size[i]);
	}
	return true;
}

/* The steps of y (each of w numbers) from last to first, in place. */
static void turn_round(float *y, int steps, int w)
{
	for (int a = 0, b = steps - 1; a < b; a++, b--) std::swap_ranges(y + (size_t) a * w, y + (size_t) (a + 1) * w, y + (size_t) b * w);
}

extern "C" float *seq_et_run(SeqEt *e, const float *feat, int n, int vocab, int *tout)
{
	*tout = 0;
	if (n <= 0) return nullptr;
	if (vocab != e->vocab) {
		std::snprintf(g_err, sizeof g_err, "%d tokens, expected %d", e->vocab, vocab);
		return nullptr;
	}
	const int    S = e->steps, K = e->wide, F = e->nfeat, H = e->hidden, t2 = (n - 1) / 2 + 1, pieces = (t2 + S - 1) / S;
	const size_t all = (size_t) S * pieces, state = (size_t) H;

	/* K - 1 empty points before the ink, and as many as needed after */
	std::vector<float> x((2 * all + 2 * K) * F, 0.0f), real(2 * all + 2 * K, 0.0f), y(all * e->c2);
	std::memcpy(x.data() + (size_t) (K - 1) * F, feat, sizeof(float) * (size_t) n * F);
	std::fill(real.begin() + K - 1, real.begin() + K - 1 + n, 1.0f);
	for (int p = 0; p < pieces; p++) {
		size_t at = (size_t) 2 * S * p, size = (size_t) S * e->c2;
		auto   tx = from_blob(x.data() + at * F, { 1, 2 * S + 2 * K - 3, F });
		auto   tm = from_blob(real.data() + at + K / 2, { 1, 1, 2 * S + K - 2 });
		float *to = y.data() + size * p;
		if (!run(e, "front", { EValue(tx), EValue(tm) }, &to, &size, 1)) return nullptr;
	}
	int w = e->c2;
	for (int l = 0; l < e->layers; l++) {
		std::string        name = "layer" + std::to_string(l);
		std::vector<float> back(all * w, 0.0f), f(all * H), b(all * H), st(4 * state, 0.0f), next(4 * state);
		std::copy(y.begin(), y.begin() + (size_t) t2 * w, back.begin());
		turn_round(back.data(), t2, w);
		for (int p = 0; p < pieces; p++) {
			size_t at = (size_t) S * p, part = (size_t) S * H;
			auto   tf = from_blob(y.data() + at * w, { S, w }), tb = from_blob(back.data() + at * w, { S, w });
			auto   s0 = from_blob(st.data(), { 1, H }), s1 = from_blob(st.data() + state, { 1, H });
			auto   s2 = from_blob(st.data() + 2 * state, { 1, H }), s3 = from_blob(st.data() + 3 * state, { 1, H });
			float *to[]   = { f.data() + at * H, b.data() + at * H, next.data(), next.data() + state, next.data() + 2 * state, next.data() + 3 * state };
			size_t size[] = { part, part, state, state, state, state };
			if (!run(e, name, { EValue(tf), EValue(tb), EValue(s0), EValue(s1), EValue(s2), EValue(s3) }, to, size, 6)) return nullptr;
			st.swap(next);
		}
		turn_round(b.data(), t2, H);
		y.resize(all * 2 * H);
		for (size_t t = 0; t < all; t++) {
			std::memcpy(&y[t * 2 * H], &f[t * H], sizeof(float) * H);
			std::memcpy(&y[t * 2 * H + H], &b[t * H], sizeof(float) * H);
		}
		w = 2 * H;
	}
	float *lp = (float *) std::malloc(sizeof(float) * all * vocab);
	if (!lp) return nullptr;
	for (int p = 0; p < pieces; p++) {
		size_t size = (size_t) S * vocab;
		auto   t    = from_blob(y.data() + (size_t) S * p * w, { S, w });
		float *to   = lp + size * p;
		if (!run(e, "out", { EValue(t) }, &to, &size, 1)) {
			std::free(lp);
			return nullptr;
		}
	}
	*tout = t2;
	return lp;
}
