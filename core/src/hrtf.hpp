// Head filters from the horizontal-plane table (web/src/lib/core/ku100-horizontal.bin).
//
// Each direction is stored as a log magnitude per ear plus one interaural time difference
// (tools/make_hrtf_asset.py explains where both come from). A filter is rebuilt for any sample
// rate and FFT size as a minimum-phase response with that magnitude, delayed by the ITD at the
// far ear. Phase beyond the ITD is perceptually negligible for head filters (Kulkarni, Isabelle
// and Colburn 1999, JASA 105(5)), and building from magnitude and delay separately is what lets
// directions between the measured ones be interpolated without comb filtering.
//
// Minimum phase comes from the homomorphic method (Oppenheim and Schafer, Discrete-Time Signal
// Processing, section 13.8): the real cepstrum of the log magnitude, folded onto positive
// quefrencies, is the complex cepstrum of the minimum-phase filter.
#pragma once
#include "fft.hpp"

namespace ss {

struct HrtfTable {
  int dirs = 0, bins = 0, ref_nfft = 0;
  float ref_rate = 0.f, step_deg = 0.f;
  const float* itd = nullptr;
  const short* mag = nullptr;  // [dirs][2][bins], 0.01 dB

  // Parses the table in place (no copy); false if the bytes are not a table.
  bool parse(const unsigned char* p, unsigned long size) {
    if (size < 24 || p[0] != 'S' || p[1] != 'S' || p[2] != 'H' || p[3] != '1') return false;
    unsigned int d, k, nf;
    __builtin_memcpy(&d, p + 4, 4);
    __builtin_memcpy(&k, p + 8, 4);
    __builtin_memcpy(&ref_rate, p + 12, 4);
    __builtin_memcpy(&nf, p + 16, 4);
    __builtin_memcpy(&step_deg, p + 20, 4);
    unsigned long need = 24ul + 4ul * d + 2ul * d * 2ul * k;
    if (d == 0 || k < 2 || size < need || (((unsigned long)p) & 3)) return false;
    dirs = (int)d;
    bins = (int)k;
    ref_nfft = (int)nf;
    itd = (const float*)(p + 24);
    mag = (const short*)(p + 24 + 4ul * d);
    return true;
  }

  // Log magnitude (dB) of both ears on the table's bins and the ITD for azimuth az_deg
  // (positive to the left), interpolated linearly between the two nearest stored directions.
  void direction(double az_deg, double* db_l, double* db_r, double* itd_s) const {
    double a = az_deg + 180.0;
    a -= 360.0 * floor_(a / 360.0);
    double pos = a / step_deg;
    int i0 = (int)floor_(pos);
    double t = pos - i0;
    i0 %= dirs;
    int i1 = (i0 + 1) % dirs;
    for (int k = 0; k < bins; ++k) {
      db_l[k] = 0.01 * ((1.0 - t) * mag[(i0 * 2 + 0) * bins + k] + t * mag[(i1 * 2 + 0) * bins + k]);
      db_r[k] = 0.01 * ((1.0 - t) * mag[(i0 * 2 + 1) * bins + k] + t * mag[(i1 * 2 + 1) * bins + k]);
    }
    *itd_s = (1.0 - t) * itd[i0] + t * itd[i1];
  }
};

// A binaural filter pair on the rfft bins of an n-point frame.
struct EarPair {
  Cpx* l = nullptr;
  Cpx* r = nullptr;
};

// Builds the filter pair for az_deg at `rate` on n-point frames. `fft` must be an n-point plan.
// Scratch comes from the arena; the result stays allocated.
inline EarPair make_ear_pair(const HrtfTable& t, const RealFft& fft, double rate, double az_deg) {
  int n = fft.n, nb = n / 2 + 1;
  EarPair out{alloc<Cpx>(nb), alloc<Cpx>(nb)};
  unsigned long m = mark();
  double* db[2] = {alloc<double>(t.bins), alloc<double>(t.bins)};
  double itd;
  t.direction(az_deg, db[0], db[1], &itd);
  float* cep = alloc<float>(n);
  Cpx* spec = alloc<Cpx>(nb);
  double bin_hz_table = (double)t.ref_rate / t.ref_nfft;
  for (int ear = 0; ear < 2; ++ear) {
    // Log amplitude (natural log) on this frame's bins, linear in frequency between table bins.
    for (int k = 0; k < nb; ++k) {
      double p = (k * rate / n) / bin_hz_table;
      int j = (int)floor_(p);
      double v;
      if (j >= t.bins - 1) {
        v = db[ear][t.bins - 1];
      } else {
        double u = p - j;
        v = (1.0 - u) * db[ear][j] + u * db[ear][j + 1];
      }
      spec[k] = {(float)(v * (kLn10 / 20.0)), 0.0f};
    }
    fft.inverse(spec, cep);  // real cepstrum
    for (int i = 1; i < n / 2; ++i) cep[i] *= 2.0f;
    for (int i = n / 2 + 1; i < n; ++i) cep[i] = 0.0f;
    fft.forward(cep, spec);  // complex log spectrum of the minimum-phase filter
    double delay = ear == 0 ? max_(0.0, -itd) : max_(0.0, itd);
    Cpx* dst = ear == 0 ? out.l : out.r;
    for (int k = 0; k < nb; ++k) {
      double amp = exp_((double)spec[k].re);
      double phase = (double)spec[k].im - kTwoPi * (k * rate / n) * delay;
      double s, c;
      sincos_(phase, &s, &c);
      dst[k] = {(float)(amp * c), (float)(amp * s)};
    }
  }
  release(m);
  return out;
}

}  // namespace ss
