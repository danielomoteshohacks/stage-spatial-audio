// Loudness and peaks after ITU-R BS.1770-4 and EBU Tech 3341 / 3342, and the output limiter.
//
// K-weighting is a high shelf (+4 dB above about 1.7 kHz) followed by a high-pass (the RLB
// curve). The standard tabulates the coefficients at 48 kHz only; at other rates both stages are
// re-derived from their analogue prototypes with the bilinear transform, with the parameters
// Brecht De Man fitted to the 48 kHz table (the same derivation as src/stage/guard/loudness.py,
// which reproduces the table to about 1e-8). At 48 kHz the table itself is used.
#pragma once
#include "arena.hpp"
#include "ssmath.hpp"

namespace ss {

struct Biquad {
  double b0, b1, b2, a1, a2;
  double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  double run(double x) {
    double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
    x2 = x1; x1 = x; y2 = y1; y1 = y;
    return y;
  }
};

inline void k_weighting(double rate, Biquad* shelf, Biquad* hp) {
  if (rate == 48000.0) {
    *shelf = {1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241,
              0.73248077421585};
    *hp = {1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621};
    return;
  }
  const double gain_db = 3.99984385397, q = 0.7071752369554193, fc = 1681.9744509555319;
  const double vb_exp = 0.499666774155, hp_q = 0.5003270373253953, hp_fc = 38.13547087613982;
  double k = tan_(kPi * fc / rate);
  double vh = db_to_gain(gain_db), vb = pow_(vh, vb_exp);
  double a0 = 1.0 + k / q + k * k;
  *shelf = {(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0,
            (vh - vb * k / q + k * k) / a0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
  k = tan_(kPi * hp_fc / rate);
  a0 = 1.0 + k / hp_q + k * k;
  *hp = {1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / hp_q + k * k) / a0};
}

constexpr double kLufsOffset = -0.691;  // a full-scale 1 kHz sine in one channel reads -3.01
inline double energy_to_lufs(double e) { return e > 0.0 ? kLufsOffset + power_to_db(e) : -1e9; }

// Channel-summed mean square of each 100 ms step of the K-weighted signal (stereo channels have
// weight 1). Every gated measure is a sliding mean of these: momentary is 4 steps, short-term 30.
// `steps` needs n / round(0.1 rate) entries; returns how many were written.
inline long step_energies(const float* const* ch, int channels, long n, double rate,
                          double* steps) {
  long step = lround_(0.1 * rate);
  long count = step > 0 ? n / step : 0;
  for (long i = 0; i < count; ++i) steps[i] = 0.0;
  for (int c = 0; c < channels; ++c) {
    Biquad s, h;
    k_weighting(rate, &s, &h);
    const float* x = ch[c];
    for (long i = 0; i < count; ++i) {
      double acc = 0.0;
      const float* p = x + i * step;
      for (long j = 0; j < step; ++j) {
        double y = h.run(s.run((double)p[j]));
        acc += y * y;
      }
      steps[i] += acc / (double)step;
    }
  }
  return count;
}

// Sliding means of `per` steps (hop of one step) into `out`; returns the window count.
inline long window_energies(const double* steps, long count, long per, double* out) {
  if (count < per) return 0;
  double acc = 0.0;
  for (long i = 0; i < per; ++i) acc += steps[i];
  long w = 0;
  out[w++] = acc / per;
  for (long i = per; i < count; ++i) {
    acc += steps[i] - steps[i - per];
    out[w++] = (acc < 0 ? 0 : acc) / per;  // the running sum may round slightly below zero
  }
  return w;
}

// BS.1770-4 integrated loudness of 400 ms block energies: absolute gate -70 LUFS, relative gate
// 10 LU below the mean of the blocks above the absolute gate. -1e9 stands for minus infinity.
inline double gated_loudness(const double* blocks, long count) {
  double sum = 0;
  long kept = 0;
  for (long i = 0; i < count; ++i)
    if (energy_to_lufs(blocks[i]) > -70.0) { sum += blocks[i]; ++kept; }
  if (kept == 0) return -1e9;
  double relative = energy_to_lufs(sum / kept) - 10.0;
  double sum2 = 0;
  long kept2 = 0;
  for (long i = 0; i < count; ++i) {
    double l = energy_to_lufs(blocks[i]);
    if (l > -70.0 && l > relative) { sum2 += blocks[i]; ++kept2; }
  }
  return kept2 ? energy_to_lufs(sum2 / kept2) : -1e9;
}

inline void sort_doubles(double* a, long n) {  // heapsort: no recursion, no allocation
  auto sift = [&](long i, long len) {
    for (;;) {
      long c = 2 * i + 1;
      if (c >= len) return;
      if (c + 1 < len && a[c + 1] > a[c]) ++c;
      if (a[i] >= a[c]) return;
      double t = a[i]; a[i] = a[c]; a[c] = t;
      i = c;
    }
  };
  for (long i = n / 2 - 1; i >= 0; --i) sift(i, n);
  for (long end = n - 1; end > 0; --end) {
    double t = a[0]; a[0] = a[end]; a[end] = t;
    sift(0, end);
  }
}

struct LoudnessReport {
  double integrated = -1e9;     // LUFS
  double momentary_max = -1e9;  // LUFS, 400 ms
  double short_term_max = -1e9; // LUFS, 3 s
  double range = 0.0;           // LU, EBU Tech 3342
};

inline LoudnessReport loudness(const float* const* ch, int channels, long n, double rate) {
  LoudnessReport r;
  unsigned long m = mark();
  long cap = n / lround_(0.1 * rate) + 2;
  double* steps = alloc<double>(cap);
  double* win = alloc<double>(cap);
  if (!steps || !win) { release(m); return r; }
  long count = step_energies(ch, channels, n, rate, steps);
  long nb = window_energies(steps, count, 4, win);
  r.integrated = gated_loudness(win, nb);
  for (long i = 0; i < nb; ++i) r.momentary_max = max_(r.momentary_max, energy_to_lufs(win[i]));
  long ns = window_energies(steps, count, 30, win);
  // Loudness range: short-term values above -70 LUFS and above (their mean - 20 LU); the spread
  // between their 10th and 95th percentiles.
  double sum = 0;
  long kept = 0;
  for (long i = 0; i < ns; ++i) {
    double l = energy_to_lufs(win[i]);
    r.short_term_max = max_(r.short_term_max, l);
    if (l > -70.0) { sum += win[i]; ++kept; }
  }
  if (kept > 1) {
    double gate = energy_to_lufs(sum / kept) - 20.0;
    long k = 0;
    for (long i = 0; i < ns; ++i) {
      double l = energy_to_lufs(win[i]);
      if (l > -70.0 && l > gate) steps[k++] = l;  // reuse the steps buffer
    }
    if (k > 1) {
      sort_doubles(steps, k);
      auto pct = [&](double p) {
        double pos = p * (k - 1);
        long i = (long)floor_(pos);
        double t = pos - i;
        return i + 1 < k ? steps[i] * (1 - t) + steps[i + 1] * t : steps[i];
      };
      r.range = pct(0.95) - pct(0.10);
    }
  }
  release(m);
  return r;
}

// Integrated loudness of the mono fold-down (L + R) / 2 played in both channels.
inline LoudnessReport mono_loudness(const float* l, const float* r, long n, double rate) {
  LoudnessReport out;
  long step = lround_(0.1 * rate);
  long count = step > 0 ? n / step : 0;
  unsigned long m = mark();
  double* steps = alloc<double>(count + 2);
  double* win = alloc<double>(count + 2);
  if (!steps || !win) { release(m); return out; }
  Biquad s, h;
  k_weighting(rate, &s, &h);
  for (long i = 0; i < count; ++i) {
    double acc = 0.0;
    for (long j = i * step; j < (i + 1) * step; ++j) {
      double y = h.run(s.run(0.5 * ((double)l[j] + (double)r[j])));
      acc += y * y;
    }
    steps[i] = 2.0 * acc / (double)step;  // the same signal in two channels
  }
  long nb = window_energies(steps, count, 4, win);
  out.integrated = gated_loudness(win, nb);
  release(m);
  return out;
}

// Modified Bessel function I0 by its power series (converges for every argument used here).
inline double bessel_i0(double x) {
  double sum = 1.0, term = 1.0, q = x * x / 4.0;
  for (int k = 1; k < 60; ++k) {
    term *= q / ((double)k * k);
    sum += term;
    if (term < sum * 1e-17) break;
  }
  return sum;
}

// True peak (BS.1770-4 Annex 2): the largest absolute value after oversampling by 4 (by 2 at
// 96 kHz and above). The interpolator is a Kaiser-windowed sinc (beta 7, cut at 0.95 of the
// original Nyquist frequency), 24 taps per phase, centred on a sample so phase 0 is the sample
// itself and phases 1 to 3 fall exactly a quarter, a half and three quarters between samples;
// each phase is normalised to unit gain at DC. The standard's own example filter has 12 taps per
// phase; twice that keeps the reading within about 0.05 dB up to 0.4 of the sample rate.
// Returns linear amplitude.
inline double true_peak(const float* x, long n, double rate) {
  const int over = rate >= 96000.0 ? 2 : 4;
  const int taps = 24;
  const int half = taps / 2;
  float h[4][24];
  const double i0b = bessel_i0(7.0);
  for (int p = 1; p < over; ++p) {
    double sum = 0.0;
    double hp[24];
    for (int k = 0; k < taps; ++k) {
      // Tap k weighs sample i + k - half + 1 for the point p / over after sample i.
      double t = (double)(k - half + 1) - (double)p / over;
      double fc = 0.95;
      double s = t == 0.0 ? fc : sin_(kPi * fc * t) / (kPi * t);
      double r = t / (half + 0.5);
      double w = bessel_i0(7.0 * sqrt_(max_(0.0, 1.0 - r * r))) / i0b;
      hp[k] = s * w;
      sum += hp[k];
    }
    for (int k = 0; k < taps; ++k) h[p][k] = (float)(hp[k] / sum);
  }
  double peak = 0.0;
  for (long i = 0; i < n; ++i) peak = max_(peak, fabs_((double)x[i]));
  for (long i = half - 1; i + half < n; ++i) {
    const float* base = x + i - half + 1;
    for (int p = 1; p < over; ++p) {
      float acc = 0.0f;
      for (int k = 0; k < taps; ++k) acc += h[p][k] * base[k];
      double a = fabs_((double)acc);
      if (a > peak) peak = a;
    }
  }
  return peak;
}

// Transparent zero-phase peak limiter for a finished offline render (the method of
// src/stage/spatial/upmix.py limit_peaks). The needed gain at each sample keeps it under the
// ceiling; the applied gain is the minimum of that need over a 40 ms window, then a 40 ms moving
// average of the minimum. Every averaged value comes from windows that contain the sample, so
// the gain never exceeds what the sample needs, and it changes smoothly enough not to be heard.
// Both channels get the same gain so the image does not move. Returns the deepest cut in dB.
//
// It streams: the sliding minimum (a monotonic deque) and the moving average each keep only a
// window's worth of values in ring buffers, so a ten-minute render needs a few kilobytes here
// instead of several arrays as long as the song.
inline double limit_peaks(float* l, float* r, long n, double rate, double ceiling_db) {
  const float ceiling = (float)db_to_gain(ceiling_db);
  bool any = false;
  for (long i = 0; i < n && !any; ++i) any = fabs_(l[i]) > ceiling || fabs_(r[i]) > ceiling;
  if (!any) return 0.0;
  long w = lround_(0.04 * rate);
  if (w < 1) w = 1;
  const long half = w / 2, ahead = w - 1 - half;  // window [i - half, i + ahead]
  long cap = 1;
  while (cap < 2 * w + 4) cap <<= 1;
  const long mask = cap - 1;
  unsigned long m = mark();
  long* dq = alloc<long>(cap);        // indices into need, increasing need values
  float* needs = alloc<float>(cap);   // need[j] for recent j
  float* mins = alloc<float>(cap);    // mn[j] for recent j
  if (!dq || !needs || !mins) { release(m); return 0.0; }
  auto need_at = [&](long j) {
    float p = fabs_(l[j]) > fabs_(r[j]) ? (float)fabs_(l[j]) : (float)fabs_(r[j]);
    return p > ceiling ? ceiling / p : 1.0f;
  };
  long head = 0, tail = 0;  // deque positions (monotonic counters, masked on access)
  long pushed = 0;          // need[0 .. pushed) entered
  long made = 0;            // mn[0 .. made) computed
  double sum = 0.0;         // sum of mn over the averaging window of the current output sample
  long sum_lo = 0, sum_hi = 0;  // the window [sum_lo, sum_hi) currently summed
  double deepest = 1.0;
  for (long i = 0; i < n; ++i) {
    long want = i + ahead < n - 1 ? i + ahead : n - 1;  // last mn index this output needs
    while (made <= want) {
      long j = made;
      long hi = j + ahead < n - 1 ? j + ahead : n - 1;
      while (pushed <= hi) {
        float v = need_at(pushed);
        needs[pushed & mask] = v;
        while (tail > head && needs[dq[(tail - 1) & mask] & mask] >= v) --tail;
        dq[tail++ & mask] = pushed++;
      }
      long lo = j - half;
      while (dq[head & mask] < lo) ++head;
      mins[j & mask] = needs[dq[head & mask] & mask];
      ++made;
    }
    long a = i - half < 0 ? 0 : i - half;
    while (sum_hi <= want) sum += mins[sum_hi++ & mask];
    while (sum_lo < a) sum -= mins[sum_lo++ & mask];
    double g = sum / (double)(sum_hi - sum_lo);
    float nd = needs[i & mask];
    if (g > nd) g = nd;  // rounding in the running sum must never let a peak through
    if (g < deepest) deepest = g;
    l[i] = (float)(l[i] * g);
    r[i] = (float)(r[i] * g);
  }
  release(m);
  return gain_to_db(deepest);
}

}  // namespace ss
