// Freestanding maths for the SoundStage core.
//
// The WebAssembly build has no C library (it is compiled with -nostdlib so the module stays a
// few tens of kilobytes and starts instantly), so the handful of transcendental functions the
// DSP needs are written here. Each one reduces its argument to a small interval and evaluates a
// short series there; tests/test_core.cpp checks every function against the host libm to a
// relative error below 1e-14 over the ranges the engine uses.
#pragma once

namespace ss {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;
constexpr double kLn2 = 0.69314718055994530942;
constexpr double kLn10 = 2.30258509299404568402;

inline double fabs_(double x) { return __builtin_fabs(x); }
inline double sqrt_(double x) { return __builtin_sqrt(x); }
inline float sqrtf_(float x) { return __builtin_sqrtf(x); }
inline double floor_(double x) { return __builtin_floor(x); }
inline double min_(double a, double b) { return a < b ? a : b; }
inline double max_(double a, double b) { return a > b ? a : b; }
inline double clamp_(double x, double lo, double hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline long lround_(double x) { return (long)(x < 0 ? x - 0.5 : x + 0.5); }

inline double from_bits(unsigned long long b) {
  double d;
  __builtin_memcpy(&d, &b, 8);
  return d;
}
inline unsigned long long to_bits(double d) {
  unsigned long long b;
  __builtin_memcpy(&b, &d, 8);
  return b;
}

// 2^k for integer k, built directly from the exponent bits. Two steps keep results that fall
// in the subnormal range correct instead of flushing them to zero.
inline double pow2i(long k) {
  if (k > 1023) return from_bits(0x7ff0000000000000ULL);
  if (k < -1074) return 0.0;
  if (k < -1022) return from_bits(1ULL << (k + 1074));  // exact subnormal power of two
  return from_bits((unsigned long long)(k + 1023) << 52);
}

// e^x: x = k ln2 + r with |r| <= ln2/2, e^r by its Taylor series (14 terms leave a truncation
// error near 1e-18), then scaled by 2^k. ln2 is split in two parts (Cody and Waite) so k ln2 is
// subtracted without losing the low bits of r.
inline double exp_(double x) {
  if (x != x) return x;
  if (x > 709.78) return from_bits(0x7ff0000000000000ULL);
  if (x < -745.2) return 0.0;
  const double ln2_hi = 6.93147180369123816490e-01;
  const double ln2_lo = 1.90821492927058770002e-10;
  long k = lround_(x / kLn2);
  double r = (x - (double)k * ln2_hi) - (double)k * ln2_lo;
  double term = 1.0, sum = 1.0;
  for (int i = 1; i <= 14; ++i) {
    term *= r / (double)i;
    sum += term;
  }
  return sum * pow2i(k);
}

// ln x: x = m 2^e with m in [sqrt(1/2), sqrt(2)), then ln m = 2 atanh(s), s = (m-1)/(m+1),
// |s| < 0.172, whose odd series converges fast (11 terms leave about 1e-19).
inline double log_(double x) {
  if (x != x || x < 0.0) return from_bits(0x7ff8000000000000ULL);
  if (x == 0.0) return from_bits(0xfff0000000000000ULL);
  if (x > 1.7976931348623157e308) return x;
  long e = 0;
  if (x < 2.2250738585072014e-308) {  // subnormal: scale into the normal range first
    x *= 18014398509481984.0;          // 2^54
    e = -54;
  }
  unsigned long long b = to_bits(x);
  e += (long)((b >> 52) & 0x7ff) - 1023;
  double m = from_bits((b & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL);  // [1, 2)
  if (m > 1.4142135623730951) {
    m *= 0.5;
    e += 1;
  }
  double s = (m - 1.0) / (m + 1.0);
  double s2 = s * s, term = s, sum = 0.0;
  for (int i = 1; i <= 23; i += 2) {
    sum += term / (double)i;
    term *= s2;
  }
  return (double)e * kLn2 + 2.0 * sum;
}

inline double log10_(double x) { return log_(x) / kLn10; }
inline double pow_(double a, double b) { return a == 0.0 ? 0.0 : exp_(b * log_(a)); }
inline double db_to_gain(double db) { return exp_(db * (kLn10 / 20.0)); }
inline double gain_to_db(double g) { return 20.0 * log10_(g); }
inline double power_to_db(double p) { return 10.0 * log10_(p); }

// sin and cos: reduce by multiples of pi/2 (pi/2 in three parts, exact for |x| up to about
// 1e9), then Taylor series on [-pi/4, pi/4].
inline void sincos_(double x, double* s, double* c) {
  const double p1 = 1.5707963267341256e+00;
  const double p2 = 6.0771005065061922e-11;
  const double p3 = 2.0222662487959506e-21;
  long k = lround_(x * (2.0 / kPi));
  double r = ((x - (double)k * p1) - (double)k * p2) - (double)k * p3;
  double r2 = r * r;
  double ts = r, ss = 0.0, tc = 1.0, cc = 0.0;
  for (int i = 1; i <= 21; i += 2) {
    ss += ts;
    ts *= -r2 / (double)((i + 1) * (i + 2));
  }
  for (int i = 0; i <= 20; i += 2) {
    cc += tc;
    tc *= -r2 / (double)((i + 1) * (i + 2));
  }
  switch (((k % 4) + 4) % 4) {
    case 0: *s = ss; *c = cc; break;
    case 1: *s = cc; *c = -ss; break;
    case 2: *s = -ss; *c = -cc; break;
    default: *s = -cc; *c = ss; break;
  }
}
inline double sin_(double x) { double s, c; sincos_(x, &s, &c); return s; }
inline double cos_(double x) { double s, c; sincos_(x, &s, &c); return c; }
inline double tan_(double x) { double s, c; sincos_(x, &s, &c); return s / c; }

inline double tanh_(double x) {
  if (x > 20.0) return 1.0;
  if (x < -20.0) return -1.0;
  if (fabs_(x) < 1e-5) return x - x * x * x / 3.0;
  double e = exp_(2.0 * x);
  return (e - 1.0) / (e + 1.0);
}

}  // namespace ss
