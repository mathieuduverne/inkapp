/* net_et.cpp - see net_et.h. */
#include "net_et.h"

#include <executorch/extension/module/module.h>
#include <executorch/extension/tensor/tensor.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

using executorch::aten::ScalarType;
using executorch::extension::from_blob;
using executorch::extension::Module;

static char g_err[160];

static bool fail(const char *what, const char *why)
{
	std::snprintf(g_err, sizeof g_err, "%s: %s", what, why);
	return false;
}

struct NetEt {
	Module mod;
	int    channels = 0, size = 0, outputs = 0;
	explicit NetEt(const char *p) : mod(p, Module::LoadMode::Mmap) {}

	bool describe()
	{
		auto m = mod.method_meta("forward");
		if (!m.ok()) return fail("model.pte is not a program with a method forward", executorch::runtime::to_string(m.error()));
		if (m->num_inputs() != 1 || m->num_outputs() != 1) return fail("forward", "not one picture in and one list out");
		auto in = m->input_tensor_meta(0), out = m->output_tensor_meta(0);
		if (!in.ok() || !out.ok() || in->scalar_type() != ScalarType::Float || out->scalar_type() != ScalarType::Float)
			return fail("forward", "not floats");
		auto s = in->sizes();
		if (s.size() != 4 || s[0] != 1 || (s[1] != 1 && s[1] != 3) || s[2] != s[3] || s[2] < 8 || s[2] > 512)
			return fail("forward", "its picture is not 1 x 1 or 3 x size x size");
		channels = (int) s[1], size = (int) s[2], outputs = 1;
		for (auto n : out->sizes()) outputs *= (int) n;
		/* now, not at the first picture: an operator may be missing */
		auto e = mod.load_method("forward");
		return e == executorch::runtime::Error::Ok || fail("loading", executorch::runtime::to_string(e));
	}
};

extern "C" NetEt *net_et_load(const char *path)
{
	g_err[0] = 0;
	auto *e  = new (std::nothrow) NetEt(path);
	if (e && !e->describe()) {
		delete e;
		return nullptr;
	}
	return e;
}

extern "C" void        net_et_free(NetEt *e) { delete e; }
extern "C" int         net_et_size(const NetEt *e) { return e->size; }
extern "C" int         net_et_channels(const NetEt *e) { return e->channels; }
extern "C" int         net_et_outputs(const NetEt *e) { return e->outputs; }
extern "C" const char *net_et_error(void) { return g_err; }

extern "C" bool net_et_run(NetEt *e, const float *in, float *out)
{
	auto x = from_blob(const_cast<float *>(in), { 1, e->channels, e->size, e->size });
	auto r = e->mod.forward(x);
	if (!r.ok()) return fail("running", executorch::runtime::to_string(r.error()));
	if (r->size() != 1 || !(*r)[0].isTensor() || (*r)[0].toTensor().numel() != e->outputs) return fail("running", "unexpected output");
	std::memcpy(out, (*r)[0].toTensor().const_data_ptr<float>(), (size_t) e->outputs * sizeof(float));
	float sum = 0, top = out[0], low = out[0];
	for (int i = 0; i < e->outputs; i++) sum += out[i], top = std::max(top, out[i]), low = std::min(low, out[i]);
	if (low >= 0 && std::fabs(sum - 1) < 0.05f) return true;
	sum = 0;
	for (int i = 0; i < e->outputs; i++) sum += out[i] = std::exp(out[i] - top);
	for (int i = 0; i < e->outputs; i++) out[i] /= sum;
	return true;
}
