// Real FFT of power-of-two size, single precision samples, twiddles computed in double.
//
// A real transform of N points is done as one complex transform of N/2 points (the even and odd
// samples packed as real and imaginary parts) followed by the standard split step, which halves
// the work against a complex transform of the real signal. The complex transform is an
// iterative radix-2 decimation in time with a bit-reversal table. At the 2048 points the
// renderer uses, single precision keeps the round trip error near 1e-7 (about -140 dB), far
// below anything audible; tests/test_core.cpp checks it against a direct DFT in double.
#pragma once
#include "arena.hpp"
#include "ssmath.hpp"

namespace ss {

struct Cpx {
  float re, im;
};

inline Cpx cmul(Cpx a, Cpx b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
inline Cpx cmulc(Cpx a, Cpx b) { return {a.re * b.re + a.im * b.im, a.im * b.re - a.re * b.im}; }  // a * conj(b)
inline Cpx cadd(Cpx a, Cpx b) { return {a.re + b.re, a.im + b.im}; }
inline Cpx csub(Cpx a, Cpx b) { return {a.re - b.re, a.im - b.im}; }
inline Cpx cscale(Cpx a, float g) { return {a.re * g, a.im * g}; }
inline float cnorm(Cpx a) { return a.re * a.re + a.im * a.im; }

struct RealFft {
  int n = 0;         // real length
  int h = 0;         // complex length n/2
  int* rev = nullptr;
  Cpx* tw = nullptr;     // complex FFT twiddles e^{-2 pi i k / h}, k < h/2
  Cpx* split = nullptr;  // split twiddles e^{-2 pi i k / n}, k <= h/2
  Cpx* work = nullptr;

  bool init(int size) {
    n = size;
    h = size / 2;
    int bits = 0;
    while ((1 << bits) < h) ++bits;
    rev = alloc<int>(h);
    tw = alloc<Cpx>(h / 2 + 1);
    split = alloc<Cpx>(h + 1);
    work = alloc<Cpx>(h);
    if (!rev || !tw || !split || !work) return false;
    for (int i = 0; i < h; ++i) {
      int r = 0;
      for (int b = 0; b < bits; ++b) r |= ((i >> b) & 1) << (bits - 1 - b);
      rev[i] = r;
    }
    for (int k = 0; k <= h / 2; ++k) {
      double s, c;
      sincos_(-kTwoPi * k / h, &s, &c);
      tw[k] = {(float)c, (float)s};
    }
    for (int k = 0; k <= h; ++k) {
      double s, c;
      sincos_(-kTwoPi * k / n, &s, &c);
      split[k] = {(float)c, (float)s};
    }
    return true;
  }

  // In-place complex FFT of length h on `a` (already in bit-reversed order). inverse flips the
  // twiddle sign; no scaling.
  void cfft(Cpx* a, bool inverse) const {
    for (int len = 2; len <= h; len <<= 1) {
      int half = len >> 1, step = h / len;
      for (int i = 0; i < h; i += len) {
        for (int j = 0; j < half; ++j) {
          Cpx w = tw[j * step];
          if (inverse) w.im = -w.im;
          Cpx u = a[i + j];
          Cpx v = cmul(a[i + j + half], w);
          a[i + j] = cadd(u, v);
          a[i + j + half] = csub(u, v);
        }
      }
    }
  }

  // x: n real samples -> X: n/2 + 1 bins (unscaled, like numpy.fft.rfft).
  void forward(const float* x, Cpx* X) const {
    for (int i = 0; i < h; ++i) work[rev[i]] = {x[2 * i], x[2 * i + 1]};
    cfft(work, false);
    Cpx z0 = work[0];
    X[0] = {z0.re + z0.im, 0.0f};
    X[h] = {z0.re - z0.im, 0.0f};
    for (int k = 1; k < h; ++k) {
      Cpx a = work[k];
      Cpx b = {work[h - k].re, -work[h - k].im};  // conj(Z[h-k])
      Cpx even = cscale(cadd(a, b), 0.5f);
      Cpx odd = cscale(csub(a, b), 0.5f);        // = i * O[k]
      Cpx o = {odd.im, -odd.re};                 // divide by i
      X[k] = cadd(even, cmul(split[k], o));
    }
  }

  // X: n/2 + 1 bins -> x: n real samples, scaled by 1/n so inverse(forward(x)) == x.
  void inverse(const Cpx* X, float* x) const {
    for (int k = 0; k < h; ++k) {
      Cpx a = X[k];
      Cpx b = {X[h - k].re, -X[h - k].im};  // conj(X[h-k])
      Cpx even = cadd(a, b);                 // 2 E[k]
      Cpx w = {split[k].re, -split[k].im};   // conj twiddle
      Cpx odd = cmul(csub(a, b), w);         // 2 O[k]
      Cpx z = {even.re - odd.im, even.im + odd.re};  // E + i O, times 2
      work[rev[k]] = z;
    }
    cfft(work, true);
    float g = 1.0f / (float)n;
    for (int i = 0; i < h; ++i) {
      x[2 * i] = work[i].re * g;
      x[2 * i + 1] = work[i].im * g;
    }
  }
};

}  // namespace ss
