// The C interface of the SoundStage core: what the browser calls through WebAssembly, and what
// the native tests call directly. Every buffer lives in the core's arena; the browser allocates
// the input and output there, copies samples in, runs a render a slice at a time (so its worker
// can report progress), and reads the result straight out of linear memory.
#include "analysis.hpp"
#include "render.hpp"

#if defined(__wasm__)
#define SS_EXPORT(name) extern "C" __attribute__((export_name(#name), used))
#else
#define SS_EXPORT(name) extern "C"
#endif

namespace {
ss::HrtfTable g_table;
bool g_table_ok = false;
}  // namespace

// Bumped whenever the render changes audibly, so saved reports can say which engine made them.
SS_EXPORT(ss_version) int ss_version() { return 100; }

SS_EXPORT(ss_alloc) void* ss_alloc(unsigned long bytes) { return ss::alloc_bytes(bytes); }
SS_EXPORT(ss_mark) unsigned long ss_mark() { return ss::mark(); }
SS_EXPORT(ss_release) void ss_release(unsigned long m) { ss::release(m); }

// Takes the head filter table, which must stay where it is for as long as renders use it.
SS_EXPORT(ss_hrtf_load) int ss_hrtf_load(const unsigned char* bytes, unsigned long size) {
  g_table_ok = g_table.parse(bytes, size);
  return g_table_ok ? 1 : 0;
}

// params: the fields of RenderParams as floats, in declaration order; `count` of them (older
// callers that send fewer get the defaults for the rest).
SS_EXPORT(ss_render_create) void* ss_render_create(const float* in_l, const float* in_r,
                                                   float* out_l, float* out_r, long n, double rate,
                                                   const float* params, int count) {
  if (!g_table_ok || n <= 0 || rate < 8000.0 || rate > 384000.0) return nullptr;
  ss::Renderer* r = ss::alloc<ss::Renderer>(1);
  if (!r) return nullptr;
  *r = ss::Renderer();
  float* fields = (float*)&r->p;
  int total = (int)(sizeof(ss::RenderParams) / sizeof(float));
  for (int i = 0; i < count && i < total; ++i) fields[i] = params[i];
  r->in_l = in_l;
  r->in_r = in_r;
  r->out_l = out_l;
  r->out_r = out_r;
  r->n = n;
  r->rate = rate;
  for (long i = 0; i < n; ++i) out_l[i] = out_r[i] = 0.0f;
  if (!r->init(g_table)) return nullptr;
  return r;
}

SS_EXPORT(ss_render_step) float ss_render_step(void* r, long budget) {
  return ((ss::Renderer*)r)->step(budget);
}

SS_EXPORT(ss_render_report) const float* ss_render_report(void* r) {
  return (const float*)&((ss::Renderer*)r)->rep;
}

SS_EXPORT(ss_render_frames) long ss_render_frames(void* r) {
  return 2 * ((ss::Renderer*)r)->frames;
}

// Fills an Analysis in the arena and returns it as floats (layout in analysis.hpp), or null.
SS_EXPORT(ss_analyse) const float* ss_analyse(const float* l, const float* r, long n, double rate) {
  ss::Analysis* a = ss::alloc<ss::Analysis>(1);
  if (!a || !ss::analyse(l, r, n, rate, a)) return nullptr;
  return (const float*)a;
}

SS_EXPORT(ss_analysis_size) int ss_analysis_size() { return (int)(sizeof(ss::Analysis) / sizeof(float)); }

// Magnitude in dB of both ears' filters for az_deg at `rate`, on the 1025 bins of a 2048-point
// frame, into out[0..1024] (left) and out[1025..2049] (right). For plotting what the head does.
SS_EXPORT(ss_ear_response) int ss_ear_response(double az_deg, double rate, float* out) {
  if (!g_table_ok) return 0;
  unsigned long m = ss::mark();
  ss::RealFft fft;
  if (!fft.init(ss::kN)) { ss::release(m); return 0; }
  ss::EarPair e = ss::make_ear_pair(g_table, fft, rate, az_deg);
  if (!e.l) { ss::release(m); return 0; }
  for (int k = 0; k < ss::kBins; ++k) {
    out[k] = (float)ss::power_to_db(ss::cnorm(e.l[k]) + 1e-20);
    out[ss::kBins + k] = (float)ss::power_to_db(ss::cnorm(e.r[k]) + 1e-20);
  }
  ss::release(m);
  return 1;
}
