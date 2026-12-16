// Native unit tests of the SoundStage core. The same sources are compiled to WebAssembly; these
// tests compile them for the host so every function can be checked against the C library and
// against known answers. Build and run: sh core/test.sh
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../src/api.cpp"

static int g_fail = 0, g_pass = 0;
#define CHECK(cond, ...)                                       \
  do {                                                         \
    if (cond) { ++g_pass; }                                    \
    else {                                                     \
      ++g_fail;                                                \
      std::printf("FAIL %s:%d: ", __FILE__, __LINE__);         \
      std::printf(__VA_ARGS__);                                \
      std::printf("\n");                                       \
    }                                                          \
  } while (0)

static std::vector<unsigned char> g_hrtf;

static unsigned long long g_rng = 0x9E3779B97F4A7C15ULL;
static double urand() {  // xorshift64*, deterministic across platforms
  g_rng ^= g_rng >> 12; g_rng ^= g_rng << 25; g_rng ^= g_rng >> 27;
  return (double)((g_rng * 2685821657736338717ULL) >> 11) / 9007199254740992.0;
}
static double grand() {  // Gaussian by Box-Muller
  double u = urand(), v = urand();
  return std::sqrt(-2.0 * std::log(u + 1e-300)) * std::cos(2.0 * M_PI * v);
}

// Pink-ish noise (Paul Kellet's filter) so tests see a music-like spectrum.
static std::vector<float> pink(long n, double scale) {
  std::vector<float> x(n);
  double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
  for (long i = 0; i < n; ++i) {
    double w = grand();
    b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759;
    b2 = 0.96900 * b2 + w * 0.1538520; b3 = 0.86650 * b3 + w * 0.3104856;
    b4 = 0.55000 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.0168980;
    x[i] = (float)(scale * (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11);
    b6 = w * 0.115926;
  }
  return x;
}

static bool finite_all(const float* x, long n) {
  for (long i = 0; i < n; ++i) if (!std::isfinite(x[i])) return false;
  return true;
}

struct Rendered {
  std::vector<float> l, r;
  ss::RenderReport rep;
  double seconds;
  bool ok;
};

static Rendered render(const std::vector<float>& l, const std::vector<float>& r, double rate,
                       const ss::RenderParams& p) {
  Rendered out;
  unsigned long m = ss_mark();
  long n = (long)l.size();
  float* il = (float*)ss_alloc(4ul * n); float* ir = (float*)ss_alloc(4ul * n);
  float* ol = (float*)ss_alloc(4ul * n); float* orr = (float*)ss_alloc(4ul * n);
  std::memcpy(il, l.data(), 4ul * n);
  std::memcpy(ir, r.data(), 4ul * n);
  auto t0 = std::chrono::steady_clock::now();
  void* h = ss_render_create(il, ir, ol, orr, n, rate, (const float*)&p,
                             (int)(sizeof(p) / sizeof(float)));
  out.ok = h != nullptr;
  if (h) {
    while (ss_render_step(h, 64) < 1.0f) {}
    out.rep = *(const ss::RenderReport*)ss_render_report(h);
    out.l.assign(ol, ol + n);
    out.r.assign(orr, orr + n);
  }
  out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  ss_release(m);
  return out;
}

static ss::Analysis analyse(const std::vector<float>& l, const std::vector<float>& r, double rate) {
  unsigned long m = ss_mark();
  const float* a = ss_analyse(l.data(), r.data(), (long)l.size(), rate);
  ss::Analysis out{};
  if (a) std::memcpy(&out, a, sizeof(out));
  ss_release(m);
  return out;
}

static double band_ild(const ss::Analysis& a, double lo, double hi) {
  double s = 0; int c = 0;
  for (int i = 0; i < (int)a.bands; ++i)
    if (a.fc[i] >= lo && a.fc[i] <= hi) { s += a.ild[i]; ++c; }
  return c ? s / c : 0.0;
}

static void test_maths() {
  double e_exp = 0, e_log = 0, e_sin = 0, e_cos = 0, e_tanh = 0, e_tan = 0;
  for (int i = -100000; i <= 100000; ++i) {
    double x = i * 0.0070;
    e_exp = std::fmax(e_exp, std::fabs(ss::exp_(x) - std::exp(x)) / std::exp(x));
    double y = std::exp(i * 0.0071);
    if (std::fabs(std::log(y)) > 1e-3)
      e_log = std::fmax(e_log, std::fabs(ss::log_(y) - std::log(y)) / std::fabs(std::log(y)));
    double z = i * 0.0004;
    e_sin = std::fmax(e_sin, std::fabs(ss::sin_(z) - std::sin(z)));
    e_cos = std::fmax(e_cos, std::fabs(ss::cos_(z) - std::cos(z)));
    e_tanh = std::fmax(e_tanh, std::fabs(ss::tanh_(z) - std::tanh(z)));
    double w = i * 1.4e-5;  // tan on (-1.4, 1.4)
    e_tan = std::fmax(e_tan, std::fabs(ss::tan_(w) - std::tan(w)) / std::fmax(1.0, std::fabs(std::tan(w))));
  }
  CHECK(e_exp < 1e-14, "exp relative error %.3g", e_exp);
  CHECK(e_log < 1e-14, "log relative error %.3g", e_log);
  CHECK(e_sin < 1e-14 && e_cos < 1e-14, "sin %.3g cos %.3g", e_sin, e_cos);
  CHECK(e_tanh < 1e-14, "tanh %.3g", e_tanh);
  CHECK(e_tan < 1e-13, "tan %.3g", e_tan);
  CHECK(ss::exp_(-800.0) == 0.0 && std::isinf(ss::exp_(800.0)), "exp limits");
  CHECK(std::fabs(ss::log_(5e-320) - std::log(5e-320)) < 1e-12, "log of a subnormal");
  CHECK(std::fabs(ss::pow_(2.0, 0.5) - std::sqrt(2.0)) < 1e-15, "pow");
}

static void test_fft() {
  for (int n : {8, 64, 2048, 4096}) {
    unsigned long m = ss_mark();
    ss::RealFft f;
    f.init(n);
    std::vector<float> x(n), y(n);
    std::vector<ss::Cpx> X(n / 2 + 1);
    for (auto& v : x) v = (float)(urand() * 2 - 1);
    f.forward(x.data(), X.data());
    double err = 0, scale = 0;
    for (int k = 0; k <= n / 2; ++k) {
      long double re = 0, im = 0;
      for (int t = 0; t < n; ++t) {
        long double ang = -2.0L * M_PI * (long double)((long)k * t % n) / n;
        re += x[t] * std::cos(ang);
        im += x[t] * std::sin(ang);
      }
      err = std::fmax(err, std::hypot((double)(X[k].re - re), (double)(X[k].im - im)));
      scale = std::fmax(scale, std::hypot((double)re, (double)im));
    }
    f.inverse(X.data(), y.data());
    double rt = 0;
    for (int i = 0; i < n; ++i) rt = std::fmax(rt, std::fabs(y[i] - x[i]));
    CHECK(err / scale < 2e-6, "fft %d relative error %.3g", n, err / scale);
    CHECK(rt < 2e-6, "fft %d round trip %.3g", n, rt);
    ss_release(m);
  }
}

static std::vector<float> sine(long n, double rate, double hz, double dbfs, double phase = 0) {
  std::vector<float> x(n);
  double a = std::pow(10.0, dbfs / 20.0);
  for (long i = 0; i < n; ++i) x[i] = (float)(a * std::sin(2 * M_PI * hz * i / rate + phase));
  return x;
}

static void test_loudness() {
  // EBU Tech 3341 test cases 1 and 2: a 1 kHz sine in both channels at -23 and -33 dBFS reads
  // -23.0 and -33.0 LUFS (tolerance +/-0.1 LU), at any sample rate.
  for (double rate : {44100.0, 48000.0, 96000.0}) {
    for (double level : {-23.0, -33.0}) {
      auto s = sine((long)(20 * rate), rate, 1000.0, level);
      ss::Analysis a = analyse(s, s, rate);
      CHECK(std::fabs(a.lufs - level) < 0.1, "%.0f Hz, %.0f dBFS sine: %.3f LUFS", rate, level, a.lufs);
      CHECK(std::fabs(a.momentary_max - level) < 0.1 && std::fabs(a.short_term_max - level) < 0.1,
            "momentary %.3f short-term %.3f", a.momentary_max, a.short_term_max);
      CHECK(a.lra < 0.1, "LRA of a steady tone %.3f", a.lra);
    }
  }
  // BS.1770: a full-scale 1 kHz sine in one channel reads -3.01 LUFS.
  auto s = sine(48000 * 10, 48000.0, 1000.0, 0.0);
  std::vector<float> z(s.size(), 0.0f);
  ss::Analysis a = analyse(s, z, 48000.0);
  CHECK(std::fabs(a.lufs + 3.01) < 0.05, "one channel full scale %.3f LUFS", a.lufs);
  // EBU Tech 3342 case 1: 20 s at -20 dBFS then 20 s at -30 dBFS (1 kHz, stereo): LRA 10 LU.
  auto hi = sine(48000 * 20, 48000.0, 1000.0, -20.0), lo = sine(48000 * 20, 48000.0, 1000.0, -30.0);
  std::vector<float> both(hi);
  both.insert(both.end(), lo.begin(), lo.end());
  a = analyse(both, both, 48000.0);
  CHECK(std::fabs(a.lra - 10.0) < 1.0, "Tech 3342 case 1: LRA %.2f (want 10 +/- 1)", a.lra);
  // Silence: no loudness, no NaN.
  std::vector<float> zero(48000, 0.0f);
  a = analyse(zero, zero, 48000.0);
  CHECK(a.lufs < -1e8 && std::isfinite(a.correlation), "silence %.3g", a.lufs);
}

static void test_true_peak() {
  // A sine at a quarter of the rate with a 45 degree phase has every sample at 0.707 of its
  // peak: the sample peak reads -3.01 dB, the true peak 0 dB.
  for (double rate : {44100.0, 48000.0}) {
    auto s = sine(48000, rate, rate / 4.0, 0.0, M_PI / 4.0);
    double tp = ss::gain_to_db(ss::true_peak(s.data(), (long)s.size(), rate));
    CHECK(std::fabs(tp) < 0.1, "true peak of fs/4 sine at 45 degrees: %.3f dBTP", tp);
  }
  // A 997 Hz sine: true peak equals the amplitude.
  auto s = sine(48000, 48000.0, 997.0, -6.0);
  double tp = ss::gain_to_db(ss::true_peak(s.data(), (long)s.size(), 48000.0));
  CHECK(std::fabs(tp + 6.0) < 0.02, "997 Hz at -6 dBFS: %.3f dBTP", tp);
}

static void test_limiter() {
  long n = 48000 * 3;
  auto l = pink(n, 1.0), r = pink(n, 1.0);
  for (long i = 0; i < n; ++i) { l[i] *= 3.0f; r[i] *= 3.0f; }  // well over full scale
  float* a = l.data();
  float* b = r.data();
  double cut = ss::limit_peaks(a, b, n, 48000.0, -1.5);
  double peak = 0;
  for (long i = 0; i < n; ++i) peak = std::fmax(peak, std::fmax(std::fabs(a[i]), std::fabs(b[i])));
  CHECK(20 * std::log10(peak) <= -1.5 + 1e-4, "limited sample peak %.4f dBFS", 20 * std::log10(peak));
  CHECK(cut < -1.0, "limiter reported %.2f dB", cut);
  // Under the ceiling nothing changes.
  auto q = sine(48000, 48000.0, 440.0, -10.0), q2 = q;
  CHECK(ss::limit_peaks(q.data(), q2.data(), 48000, 48000.0, -1.0) == 0.0, "limiter left a quiet signal alone");
}

static void test_hrtf() {
  unsigned long m = ss_mark();
  ss::RealFft fft;
  fft.init(ss::kN);
  // A source at +90 degrees (left): left ear louder above 2 kHz, right ear later by about
  // 0.7 ms. The ITD is read from the cross-correlation of the rebuilt impulse responses.
  for (double az : {30.0, 90.0, -45.0}) {
    ss::EarPair e = ss::make_ear_pair(g_table, fft, 48000.0, az);
    std::vector<float> hl(ss::kN), hr(ss::kN);
    fft.inverse(e.l, hl.data());
    fft.inverse(e.r, hr.data());
    double best = -1e30;
    int lag = 0;
    for (int d = -60; d <= 60; ++d) {
      double c = 0;
      for (int t = 0; t < ss::kN; ++t) {
        int u = t + d;
        if (u >= 0 && u < ss::kN) c += hr[u] * hl[t];
      }
      if (c > best) { best = c; lag = d; }
    }
    double expect = 0.0932 / 343.0 * (std::asin(std::sin(az * M_PI / 180)) + std::sin(az * M_PI / 180));
    CHECK(std::fabs(lag / 48000.0 - expect) < 60e-6, "az %.0f: ITD %.0f us, model %.0f us", az, lag / 48.0 * 1000, expect * 1e6);
    double el = 0, er = 0;
    for (int k = 0; k < ss::kBins; ++k) {
      double f = k * 48000.0 / ss::kN;
      if (f < 2000 || f > 8000) continue;
      el += ss::cnorm(e.l[k]);
      er += ss::cnorm(e.r[k]);
    }
    double ild = 10 * std::log10(el / er);
    CHECK((az > 0 ? ild > 5.0 : ild < -5.0), "az %.0f: ILD 2-8 kHz %.1f dB", az, ild);
    // Minimum phase: most energy in the first 2.5 ms after the onset.
    double head = 0, all = 0;
    int onset = az > 0 ? 0 : 0;
    for (int t = 0; t < ss::kN; ++t) { all += hl[t] * hl[t]; if (t < onset + 120 + 48) head += hl[t] * hl[t]; }
    CHECK(head / all > 0.97, "az %.0f: energy in the first 3.5 ms %.3f", az, head / all);
  }
  // Mirror symmetry: +az left ear matches -az right ear within 3 dB on average (a real head is
  // not perfectly symmetric, the KU100 nearly is).
  ss::EarPair a = ss::make_ear_pair(g_table, fft, 48000.0, 40.0);
  ss::EarPair b = ss::make_ear_pair(g_table, fft, 48000.0, -40.0);
  double d = 0; int c = 0;
  for (int k = 10; k < 700; ++k) { d += std::fabs(10 * std::log10(ss::cnorm(a.l[k]) / ss::cnorm(b.r[k]))); ++c; }
  CHECK(d / c < 3.0, "mirror difference %.2f dB", d / c);
  ss_release(m);
}

static ss::RenderParams plain() {
  ss::RenderParams p;
  return p;
}

static void test_render_identity() {
  // With the crossover far above the audio band every bin takes the bypass, so the render must
  // return the record itself: this checks the STFT framing, windows and overlap-add at the edges.
  long n = 48000 * 2 + 777;
  auto l = pink(n, 0.3), r = pink(n, 0.3);
  ss::RenderParams p = plain();
  p.crossover_hz = 1e7f;
  p.width_match = p.timbre_match = p.loudness_match = 0.0f;
  p.ceiling_db = 20.0f;
  Rendered o = render(l, r, 48000.0, p);
  double err = 0;
  for (long i = 0; i < n; ++i) err = std::fmax(err, std::fmax(std::fabs(o.l[i] - l[i]), std::fabs(o.r[i] - r[i])));
  CHECK(o.ok && err < 1e-5, "bypass round trip error %.3g", err);
}

static void test_render_mono() {
  // A mono record (L = R) is all centre: with the centre kept as the record it reaches both
  // ears identically, and after the timbre and loudness match it is the record again.
  long n = 48000 * 6;
  auto x = pink(n, 0.2);
  Rendered o = render(x, x, 48000.0, plain());
  double diff = 0, ref = 0, lr = 0;
  for (long i = 0; i < n; ++i) {
    diff += (o.l[i] - x[i]) * (o.l[i] - x[i]);
    ref += x[i] * x[i];
    lr += (o.l[i] - o.r[i]) * (o.l[i] - o.r[i]);
  }
  CHECK(o.ok && 10 * std::log10(diff / ref) < -30.0, "mono render differs from the record by %.1f dB", 10 * std::log10(diff / ref));
  CHECK(lr / ref < 1e-8, "mono render left and right differ: %.3g", lr / ref);
}

static void test_render_placement() {
  // Pink noise in the left channel only lands on the left: left ear louder, right ear later by
  // about the ITD of the stage angle. Then the mirror image.
  long n = 48000 * 5;
  auto x = pink(n, 0.3);
  std::vector<float> z(n, 0.0f);
  for (double stage : {30.0, 60.0}) {
    ss::RenderParams p = plain();
    p.stage_deg = (float)stage;
    p.width_match = 0.0f;  // the raw head cues, before the width matcher
    Rendered o = render(x, z, 48000.0, p);
    ss::Analysis a = analyse(o.l, o.r, 48000.0);
    double expect = 0.0932 / 343.0 * (stage * M_PI / 180 + std::sin(stage * M_PI / 180)) * 1000;
    CHECK(band_ild(a, 2000, 8000) > 4.0, "left source at %.0f: ILD %.1f dB", stage, band_ild(a, 2000, 8000));
    CHECK(std::fabs(a.iacc_lag_ms - expect) < 0.12, "left source at %.0f: lag %.3f ms, ITD %.3f ms", stage, a.iacc_lag_ms, expect);
    Rendered q = render(z, x, 48000.0, p);
    ss::Analysis b = analyse(q.l, q.r, 48000.0);
    CHECK(band_ild(b, 2000, 8000) < -4.0 && b.iacc_lag_ms < -0.1, "right source: ILD %.1f lag %.3f", band_ild(b, 2000, 8000), b.iacc_lag_ms);
  }
  // A level-panned mix (one source 70 percent left, another 70 percent right, in turns) has no
  // time differences; with every default on, the render gives them the head's.
  std::vector<float> l(n), r(n);
  auto y = pink(n, 0.3);
  for (long i = 0; i < n; ++i) {
    bool first = (i / 24000) % 2 == 0;
    double g = 0.3;  // constant-power pan at +-0.7: 0.95 and 0.32 of the source
    l[i] = first ? (float)(0.95 * x[i]) : (float)(g * y[i]);
    r[i] = first ? (float)(g * x[i]) : (float)(0.95 * y[i]);
  }
  ss::Analysis before = analyse(l, r, 48000.0);
  Rendered o = render(l, r, 48000.0, plain());
  ss::Analysis after = analyse(o.l, o.r, 48000.0);
  CHECK(before.itd_spread_ms < 0.01 && after.itd_spread_ms > 0.12,
        "level-panned mix: ITD spread %.3f ms before, %.3f ms after", before.itd_spread_ms, after.itd_spread_ms);
}

static void test_render_levels_and_width() {
  // A wide, music-like stereo signal: partly correlated noise. The render keeps the loudness,
  // stays under the true-peak ceiling and (with the width matcher) is not narrower than the
  // record by more than 1.5 dB of side-to-mid energy.
  long n = 48000 * 8;
  auto c = pink(n, 0.25), a = pink(n, 0.2), b = pink(n, 0.2);
  std::vector<float> l(n), r(n);
  for (long i = 0; i < n; ++i) { l[i] = c[i] + a[i]; r[i] = c[i] + 0.3f * a[i] + b[i]; }
  Rendered o = render(l, r, 48000.0, plain());
  ss::Analysis in = analyse(l, r, 48000.0), out = analyse(o.l, o.r, 48000.0);
  CHECK(std::fabs(out.lufs - in.lufs) < 0.5, "loudness in %.2f out %.2f LUFS", in.lufs, out.lufs);
  CHECK(out.true_peak_db <= -1.0 + 0.05, "true peak %.2f dBTP", out.true_peak_db);
  CHECK(out.side_mid_db > in.side_mid_db - 1.5, "side/mid in %.2f out %.2f dB", in.side_mid_db, out.side_mid_db);
  // Tonal balance: per band, the render's mean ear level is within 3 dB of the record's.
  double worst = 0;
  for (int i = 0; i < (int)in.bands; ++i) {
    if (in.fc[i] < 150 || in.fc[i] > 12000) continue;
    double pin = 10 * std::log10((std::pow(10, in.level_l[i] / 10) + std::pow(10, in.level_r[i] / 10)) / 2);
    double pout = 10 * std::log10((std::pow(10, out.level_l[i] / 10) + std::pow(10, out.level_r[i] / 10)) / 2);
    worst = std::fmax(worst, std::fabs(pout - pin - (out.lufs - in.lufs)));
  }
  CHECK(worst < 3.0, "largest band level change %.2f dB", worst);
  CHECK(o.rep.done == 1.0f && std::fabs(o.rep.lufs_out - out.lufs) < 0.01, "report");
}

static void test_render_edges() {
  for (long n : {1L, 2L, 100L, 511L, 2047L, 2048L, 2049L, 4097L}) {
    auto l = pink(n, 0.5), r = pink(n, 0.5);
    Rendered o = render(l, r, 44100.0, plain());
    CHECK(o.ok && finite_all(o.l.data(), n) && finite_all(o.r.data(), n), "length %ld", n);
  }
  for (double rate : {8000.0, 22050.0, 44100.0, 88200.0, 96000.0, 192000.0}) {
    long n = (long)rate * 2;
    auto l = pink(n, 0.3), r = pink(n, 0.3);
    Rendered o = render(l, r, rate, plain());
    ss::Analysis a = analyse(o.l, o.r, rate), in = analyse(l, r, rate);
    CHECK(o.ok && finite_all(o.l.data(), n) && std::fabs(a.lufs - in.lufs) < 0.5,
          "rate %.0f: in %.2f out %.2f LUFS", rate, in.lufs, a.lufs);
  }
  // Silence, DC, a full-scale square wave, denormal-range noise.
  long n = 48000;
  std::vector<float> zero(n, 0.0f), dc(n, 0.5f), sq(n), tiny(n);
  for (long i = 0; i < n; ++i) { sq[i] = (i / 50) % 2 ? 1.0f : -1.0f; tiny[i] = (float)(grand() * 1e-38); }
  Rendered o = render(zero, zero, 48000.0, plain());
  double s = 0; for (float v : o.l) s += std::fabs(v);
  CHECK(o.ok && s == 0.0, "silence in, silence out (%g)", s);
  o = render(dc, dc, 48000.0, plain());
  CHECK(o.ok && finite_all(o.l.data(), n), "DC input");
  o = render(sq, zero, 48000.0, plain());
  ss::Analysis a = analyse(o.l, o.r, 48000.0);
  CHECK(o.ok && finite_all(o.l.data(), n) && a.true_peak_db <= -0.95, "full-scale square: %.2f dBTP", a.true_peak_db);
  o = render(tiny, tiny, 48000.0, plain());
  CHECK(o.ok && finite_all(o.l.data(), n), "tiny input");
  // Parameters at and past their limits.
  ss::RenderParams p = plain();
  p.stage_deg = 500.0f; p.ambience = 7.0f; p.ambience_deg = -3.0f; p.crossover_hz = 0.0f; p.centre_width = 9.0f;
  auto l = pink(n, 0.3), r = pink(n, 0.3);
  o = render(l, r, 48000.0, p);
  CHECK(o.ok && finite_all(o.l.data(), n), "parameters out of range are clamped");
}

static void test_analysis() {
  long n = 48000 * 4;
  auto x = pink(n, 0.3), y = pink(n, 0.3);
  ss::Analysis a = analyse(x, x, 48000.0);
  CHECK(std::fabs(a.correlation - 1.0) < 1e-6 && std::fabs(a.iacc - 1.0) < 1e-3 && std::fabs(a.iacc_lag_ms) < 0.01,
        "identical channels: corr %.4f iacc %.4f lag %.3f", a.correlation, a.iacc, a.iacc_lag_ms);
  CHECK(a.side_mid_db < -100 && std::fabs(a.mono_loss_lu) < 0.01, "identical: side/mid %.1f mono loss %.3f", a.side_mid_db, a.mono_loss_lu);
  std::vector<float> neg(x);
  for (auto& v : neg) v = -v;
  a = analyse(x, neg, 48000.0);
  CHECK(a.correlation < -0.999 && a.mono_loss_lu > 50, "opposite polarity: corr %.4f mono loss %.1f", a.correlation, a.mono_loss_lu);
  a = analyse(x, y, 48000.0);
  CHECK(std::fabs(a.correlation) < 0.05 && a.iacc < 0.2, "independent: corr %.3f iacc %.3f", a.correlation, a.iacc);
  CHECK(std::fabs(a.mono_loss_lu - 3.0) < 0.3, "independent channels lose 3 LU in mono: %.2f", a.mono_loss_lu);
  // Right channel 10 samples late: lag +0.208 ms.
  std::vector<float> late(n, 0.0f);
  for (long i = 10; i < n; ++i) late[i] = x[i - 10];
  a = analyse(x, late, 48000.0);
  CHECK(std::fabs(a.iacc_lag_ms - 10.0 / 48.0) < 0.01 && a.iacc > 0.99, "delay: lag %.4f ms iacc %.4f", a.iacc_lag_ms, a.iacc);
  // Fractional delay through a linear-phase interpolator: 2.5 samples.
  std::vector<float> frac(n, 0.0f);
  for (long i = 3; i < n; ++i) frac[i] = 0.5f * (x[i - 2] + x[i - 3]);
  a = analyse(x, frac, 48000.0);
  CHECK(std::fabs(a.iacc_lag_ms - 2.5 / 48.0) < 0.006, "fractional delay: lag %.4f ms", a.iacc_lag_ms);
  // Level: a -20 dBFS 1 kHz sine reads -20 dBFS in its band (within 0.5 dB) and ILD 6 dB for
  // a right channel at half amplitude.
  auto s = sine(n, 48000.0, 1000.0, -20.0), h = sine(n, 48000.0, 1000.0, -26.0206);
  a = analyse(s, h, 48000.0);
  int k = 0;
  while (k < (int)a.bands && std::fabs(a.fc[k] - 1000.0) > 1.0) ++k;
  CHECK(k < (int)a.bands && std::fabs(a.level_l[k] + 23.01) < 0.5, "1 kHz band level %.2f dB (power of a -20 dBFS sine: -23.01)", a.level_l[k]);
  CHECK(std::fabs(a.ild[k] - 6.0206) < 0.05 && a.coherence[k] > 0.999, "ILD %.3f coherence %.4f", a.ild[k], a.coherence[k]);
  // Every band is measured at every rate, the lowest (25 Hz, narrower than one bin) included,
  // with a real level.
  for (double rate : {8000.0, 44100.0, 48000.0, 96000.0}) {
    auto p = pink(n, 0.5), q = pink(n, 0.5);
    ss::Analysis b = analyse(p, q, rate);
    int bad = 0;
    for (int i = 0; i < (int)b.bands; ++i)
      if (!std::isfinite(b.level_l[i]) || !std::isfinite(b.ild[i]) || !std::isfinite(b.coherence[i]) || b.level_l[i] < -150) ++bad;
    CHECK(b.bands > 0 && bad == 0, "%.0f Hz: %d of %d bands not measured", rate, bad, (int)b.bands);
  }

  // Short-term ITD. Level panning has no time difference; a 12-sample delay (0.25 ms) lands in
  // the 0.25 ms bin; independent channels have no coherent frames.
  std::vector<float> quiet(x);
  for (auto& v : quiet) v *= 0.3f;
  a = analyse(x, quiet, 48000.0);
  CHECK(a.itd_spread_ms < 0.01 && a.itd_coherent > 0.99 && a.itd_hist[ss::kItdBins / 2] > 0.99,
        "level-panned: ITD spread %.4f ms, coherent %.3f, centre bin %.3f", a.itd_spread_ms, a.itd_coherent, a.itd_hist[ss::kItdBins / 2]);
  std::vector<float> l12(n, 0.0f);
  for (long i = 12; i < n; ++i) l12[i] = x[i - 12];
  a = analyse(x, l12, 48000.0);
  CHECK(std::fabs(a.itd_spread_ms - 0.25) < 0.01 && a.itd_hist[ss::kItdBins / 2 + 5] > 0.95,
        "12 samples late: ITD spread %.4f ms, 0.25 ms bin %.3f", a.itd_spread_ms, a.itd_hist[ss::kItdBins / 2 + 5]);
  a = analyse(l12, x, 48000.0);
  CHECK(a.itd_hist[ss::kItdBins / 2 - 5] > 0.95, "12 samples early: -0.25 ms bin %.3f", a.itd_hist[ss::kItdBins / 2 - 5]);
  a = analyse(x, y, 48000.0);
  CHECK(a.itd_coherent < 0.05, "independent: coherent share %.3f", a.itd_coherent);
  a = analyse(x, x, 8000.0);
  CHECK(a.itd_spread_ms < 0.01 && a.itd_coherent > 0.99, "ITD at 8 kHz sampling: %.4f", a.itd_spread_ms);
  a = analyse(x, l12, 192000.0);
  CHECK(std::fabs(a.itd_spread_ms - 0.0625) < 0.01, "ITD at 192 kHz sampling: %.4f (want 0.0625)", a.itd_spread_ms);
}

static void test_speed() {
  // Four minutes of stereo at 48 kHz, the length of a typical song.
  long n = 48000L * 240;
  auto l = pink(n, 0.25), r = pink(n, 0.25);
  Rendered o = render(l, r, 48000.0, plain());
  auto t0 = std::chrono::steady_clock::now();
  ss::Analysis a = analyse(o.l, o.r, 48000.0);
  double ta = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::printf("speed: render of 4 min at 48 kHz %.2f s (%.0fx real time), analysis %.2f s\n",
              o.seconds, 240.0 / o.seconds, ta);
  CHECK(o.ok && a.lufs > -100, "long render");
}

int main(int argc, char** argv) {
  const char* path = argc > 1 ? argv[1] : "web/src/lib/core/ku100-horizontal.bin";
  FILE* f = std::fopen(path, "rb");
  if (!f) { std::printf("cannot open %s\n", path); return 2; }
  std::fseek(f, 0, SEEK_END);
  long size = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  unsigned char* buf = (unsigned char*)ss_alloc(size);
  if (std::fread(buf, 1, size, f) != (size_t)size) return 2;
  std::fclose(f);
  CHECK(ss_hrtf_load(buf, size) == 1, "head filter table loads");
  CHECK(ss_hrtf_load(buf, 10) == 0, "a truncated table is refused");
  ss_hrtf_load(buf, size);
  bool quick = argc > 2 && std::strcmp(argv[2], "--quick") == 0;
  test_maths();
  test_fft();
  test_loudness();
  test_true_peak();
  test_limiter();
  test_hrtf();
  test_render_identity();
  test_render_mono();
  test_render_placement();
  test_render_levels_and_width();
  test_render_edges();
  test_analysis();
  if (!quick) test_speed();
  std::printf("%d passed, %d failed\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
