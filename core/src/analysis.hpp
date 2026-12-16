// Measurements of a stereo or binaural signal, for comparing a render with its record.
//
// Level: integrated, momentary and short-term loudness and loudness range (BS.1770-4, EBU
// Tech 3341 and 3342), true peak, sample peak, RMS, DC offset, clipped samples.
// Image: the Pearson correlation of the two channels, the side-to-mid energy ratio, the loudness
// lost when the pair is folded to mono, and the interaural cross-correlation coefficient
// (IACC: the largest normalised cross-correlation within +/-1 ms, with its lag, which for a
// binaural signal is the dominant ITD).
// Per third-octave band (25 Hz to 20 kHz): level of each channel, of mid and side, the
// channel level difference and the magnitude-squared coherence between the channels.
//
// Short-term time differences (ITD): in each STFT frame, the cross-correlation of the two
// channels between 200 Hz and 1.6 kHz (where the ear uses timing) is searched within +/-1 ms.
// Frames whose peak is clearly coherent (normalised peak at least 0.5) add their lag, weighted by
// the frame's energy in that band, to a histogram and to an RMS spread. A stereo mix panned by
// level has its time differences at 0; a binaural render spreads them to where the head puts them.
//
// Spectra come from a Hann-windowed STFT (4096 points, hop 2048). The IACC comes from the
// accumulated cross-spectrum: its inverse transform is the long-term cross-correlation, so it is
// computed once for the whole signal, zero-padded by 8 for sub-sample lag resolution.
#pragma once
#include "fft.hpp"
#include "loudness.hpp"

namespace ss {

constexpr int kAnBands = 30;
// ITD histogram: 33 bins of 0.05 ms centred on -0.8 .. +0.8 ms; lags beyond fall in the end bins.
constexpr int kItdBins = 33;
constexpr double kItdStepMs = 0.05;

struct Analysis {
  float lufs, momentary_max, short_term_max, lra;
  float true_peak_db, peak_l_db, peak_r_db, rms_l_db, rms_r_db;
  float dc_l, dc_r, clipped;
  float correlation, side_mid_db, mono_loss_lu;
  float iacc, iacc_lag_ms;
  float bands;
  float fc[kAnBands];
  float level_l[kAnBands], level_r[kAnBands], level_mid[kAnBands], level_side[kAnBands];
  float ild[kAnBands], coherence[kAnBands];
  // RMS of the short-term ITD over coherent frames (ms), and the share of the 200 Hz to 1.6 kHz
  // energy in such frames (0..1). Then the histogram, as shares of the counted energy.
  float itd_spread_ms, itd_coherent;
  float itd_hist[kItdBins];
};

inline float db_or_floor(double p) { return p > 1e-20 ? (float)power_to_db(p) : -200.0f; }

inline bool analyse(const float* l, const float* r, long n, double rate, Analysis* a) {
  __builtin_memset(a, 0, sizeof(Analysis));
  unsigned long m = mark();
  const float* ch[2] = {l, r};
  LoudnessReport lr = loudness(ch, 2, n, rate);
  a->lufs = (float)lr.integrated;
  a->momentary_max = (float)lr.momentary_max;
  a->short_term_max = (float)lr.short_term_max;
  a->lra = (float)lr.range;
  double tp = max_(true_peak(l, n, rate), true_peak(r, n, rate));
  a->true_peak_db = tp > 0 ? (float)gain_to_db(tp) : -200.0f;

  double pl = 0, pr = 0, sl = 0, sr = 0, ql = 0, qr = 0, lrs = 0, sm = 0, ss_ = 0;
  long clip = 0;
  for (long i = 0; i < n; ++i) {
    double x = l[i], y = r[i];
    pl = max_(pl, fabs_(x));
    pr = max_(pr, fabs_(y));
    sl += x; sr += y; ql += x * x; qr += y * y; lrs += x * y;
    sm += 0.25 * (x + y) * (x + y);
    ss_ += 0.25 * (x - y) * (x - y);
    clip += (fabs_(x) >= 0.9999) + (fabs_(y) >= 0.9999);
  }
  double nn = n > 0 ? (double)n : 1.0;
  a->peak_l_db = pl > 0 ? (float)gain_to_db(pl) : -200.0f;
  a->peak_r_db = pr > 0 ? (float)gain_to_db(pr) : -200.0f;
  a->rms_l_db = db_or_floor(ql / nn);
  a->rms_r_db = db_or_floor(qr / nn);
  a->dc_l = (float)(sl / nn);
  a->dc_r = (float)(sr / nn);
  a->clipped = (float)clip;
  double ml = sl / nn, mr = sr / nn;
  double vl = ql / nn - ml * ml, vr = qr / nn - mr * mr, cv = lrs / nn - ml * mr;
  a->correlation = (vl > 0 && vr > 0) ? (float)(cv / sqrt_(vl * vr)) : 1.0f;
  a->side_mid_db = (sm > 0 && ss_ > 0) ? (float)power_to_db(ss_ / sm) : -200.0f;

  // Mono fold-down: (L + R) / 2 in both channels, against the stereo loudness. Measured in
  // blocks so no song-length buffer is needed: the K-weighting state carries across blocks.
  LoudnessReport lm = mono_loudness(l, r, n, rate);
  // A pair that cancels in mono reads 99 LU: the fold-down is silent.
  a->mono_loss_lu = lr.integrated < -1e8 ? 0.0f
                    : lm.integrated < -1e8 ? 99.0f : (float)(lr.integrated - lm.integrated);

  const int N = 4096, H = 2048, NB = N / 2 + 1;
  RealFft fft;
  float* win = alloc<float>(N);
  float* fr = alloc<float>(N);
  Cpx* XL = alloc<Cpx>(NB);
  Cpx* XR = alloc<Cpx>(NB);
  double* pL = alloc<double>(NB);
  double* pR = alloc<double>(NB);
  double* cre = alloc<double>(NB);
  double* cim = alloc<double>(NB);
  if (!fft.init(N) || !win || !fr || !XL || !XR || !pL || !pR || !cre || !cim) {
    release(m);
    return false;
  }
  for (int i = 0; i < N; ++i) win[i] = (float)(0.5 - 0.5 * cos_(kTwoPi * i / N));

  // Short-term ITD set-up: the band's bins and a table of e^{j 2 pi k tau / N} for every bin k in
  // the band and every whole-sample lag tau within 1 ms.
  int klo = (int)max_(1.0, (double)lround_(200.0 * N / rate));
  int khi = (int)min_((double)(NB - 2), (double)lround_(1600.0 * N / rate));
  int nk = khi >= klo ? khi - klo + 1 : 0;
  long maxlag = lround_(0.001 * rate);
  int nlag = (int)(2 * maxlag + 1);
  float* tc = alloc<float>((unsigned long)nk * nlag);
  float* ts = alloc<float>((unsigned long)nk * nlag);
  double* corr = alloc<double>(nlag);
  float* xre = alloc<float>(nk > 0 ? nk : 1);
  float* xim = alloc<float>(nk > 0 ? nk : 1);
  if (nk > 0 && (!tc || !ts || !corr || !xre || !xim)) {
    release(m);
    return false;
  }
  for (int j = 0; j < nlag; ++j)
    for (int k = 0; k < nk; ++k) {
      double ph = kTwoPi * (double)(klo + k) * (double)(j - maxlag) / N;
      tc[(long)j * nk + k] = (float)cos_(ph);
      ts[(long)j * nk + k] = (float)sin_(ph);
    }
  double itd_w = 0, itd_all = 0, itd_sq = 0;
  double hist[kItdBins] = {};

  for (long start = -H; start < n; start += H) {
    for (int c = 0; c < 2; ++c) {
      const float* x = ch[c];
      for (int i = 0; i < N; ++i) {
        long t = start + i;
        fr[i] = (t >= 0 && t < n) ? x[t] * win[i] : 0.0f;
      }
      fft.forward(fr, c == 0 ? XL : XR);
    }
    for (int k = 0; k < NB; ++k) {
      pL[k] += cnorm(XL[k]);
      pR[k] += cnorm(XR[k]);
      Cpx x = cmulc(XR[k], XL[k]);  // R conj(L): its inverse peaks at the right ear's lag
      cre[k] += x.re;
      cim[k] += x.im;
    }
    // This frame's time difference.
    double fl = 0, fr2 = 0;
    for (int k = 0; k < nk; ++k) {
      fl += cnorm(XL[klo + k]);
      fr2 += cnorm(XR[klo + k]);
      Cpx x = cmulc(XR[klo + k], XL[klo + k]);
      xre[k] = x.re;
      xim[k] = x.im;
    }
    double fe = sqrt_(fl * fr2);
    if (nk > 0 && fe > 1e-12) {
      itd_all += fe;
      int bj = 0;
      for (int j = 0; j < nlag; ++j) {
        const float* c = tc + (long)j * nk;
        const float* sn = ts + (long)j * nk;
        // Re((R conj L) e^{+j w tau}): peaks at the lag by which the right channel is later.
        // Single-precision products in four running sums, so the compiler can vectorise.
        float s0 = 0, s1 = 0, s2 = 0, s3 = 0;
        int k = 0;
        for (; k + 4 <= nk; k += 4) {
          s0 += xre[k] * c[k] - xim[k] * sn[k];
          s1 += xre[k + 1] * c[k + 1] - xim[k + 1] * sn[k + 1];
          s2 += xre[k + 2] * c[k + 2] - xim[k + 2] * sn[k + 2];
          s3 += xre[k + 3] * c[k + 3] - xim[k + 3] * sn[k + 3];
        }
        for (; k < nk; ++k) s0 += xre[k] * c[k] - xim[k] * sn[k];
        double acc = (double)s0 + s1 + s2 + s3;
        corr[j] = acc;
        if (acc > corr[bj]) bj = j;
      }
      if (corr[bj] / fe >= 0.5) {
        double lag = (double)(bj - maxlag);
        if (bj > 0 && bj < nlag - 1) {
          // Parabolic interpolation between whole-sample lags.
          double y0 = corr[bj - 1], y1 = corr[bj], y2 = corr[bj + 1], d = y0 - 2.0 * y1 + y2;
          if (d < 0) lag += clamp_(0.5 * (y0 - y2) / d, -0.5, 0.5);
        }
        double ms = lag / rate * 1000.0;
        itd_w += fe;
        itd_sq += fe * ms * ms;
        long b = lround_(ms / kItdStepMs) + kItdBins / 2;
        hist[b < 0 ? 0 : b >= kItdBins ? kItdBins - 1 : b] += fe;
      }
    }
  }
  a->itd_spread_ms = itd_w > 0 ? (float)sqrt_(itd_sq / itd_w) : 0.0f;
  a->itd_coherent = itd_all > 0 ? (float)(itd_w / itd_all) : 0.0f;
  for (int b = 0; b < kItdBins; ++b) a->itd_hist[b] = itd_w > 0 ? (float)(hist[b] / itd_w) : 0.0f;
  // Bands.
  int nb = 0;
  for (int i = -16; i <= 13 && nb < kAnBands; ++i) {
    double fc = 1000.0 * pow_(2.0, i / 3.0);
    if (fc > 0.45 * rate) break;
    double lo = fc * pow_(2.0, -1.0 / 6.0), hi = fc * pow_(2.0, 1.0 / 6.0);
    double bl = 0, br = 0, bre = 0, bim = 0, bm = 0, bs = 0, wsum = 0;
    // Each bin stands for the span df wide around its centre and counts in proportion to how
    // much of that span lies in the band. Below about 40 Hz a third-octave is narrower than a
    // bin (11.7 Hz at 48 kHz), and counting whole bins by their centre left the 25 or 31.5 Hz
    // band with no bin at all, depending on the rate.
    const double df = rate / N;
    int k0 = (int)(lo / df) - 1, k1 = (int)(hi / df) + 2;
    if (k0 < 0) k0 = 0;
    if (k1 > NB) k1 = NB;
    for (int k = k0; k < k1; ++k) {
      double f = (double)k * df;
      double w = (min_(hi, f + 0.5 * df) - max_(lo, f - 0.5 * df)) / df;
      if (w <= 0) continue;
      if (w > 1) w = 1;
      wsum += w;
      bl += w * pL[k]; br += w * pR[k]; bre += w * cre[k]; bim += w * cim[k];
      // |L + R|^2 = |L|^2 + |R|^2 + 2 Re(L conj R), and Re(R conj L) = Re(L conj R).
      bm += 0.25 * w * (pL[k] + pR[k] + 2.0 * cre[k]);
      bs += 0.25 * w * (pL[k] + pR[k] - 2.0 * cre[k]);
    }
    // Levels relative to a full-scale sine filling the band: the window's power gain and the
    // frame count are divided out so a level reads as dBFS power.
    double frames = (double)((n + H) / H + 1);
    double norm = 1.0 / (frames * (N * 0.375) * (N / 2.0));
    a->fc[nb] = (float)fc;
    a->level_l[nb] = db_or_floor(bl * norm);
    a->level_r[nb] = db_or_floor(br * norm);
    a->level_mid[nb] = db_or_floor(bm * norm);
    a->level_side[nb] = db_or_floor(bs * norm);
    a->ild[nb] = (bl > 1e-30 && br > 1e-30) ? (float)power_to_db(bl / br) : 0.0f;
    a->coherence[nb] = (bl > 1e-30 && br > 1e-30) ? (float)((bre * bre + bim * bim) / (bl * br)) : 0.0f;
    // A band no bin reaches (none with the weighting above, kept as a guard) reads NaN, "not
    // measured", rather than a level of nothing and a difference of 0.
    if (wsum <= 0) {
      const float nan = __builtin_nanf("");
      a->level_l[nb] = a->level_r[nb] = a->level_mid[nb] = a->level_side[nb] = nan;
      a->ild[nb] = a->coherence[nb] = nan;
    }
    ++nb;
  }
  a->bands = (float)nb;

  // IACC from the long-term cross-spectrum, zero-padded by 8 (a 32768-point inverse).
  const int Z = N * 8, ZB = Z / 2 + 1;
  RealFft big;
  Cpx* spec = alloc<Cpx>(ZB);
  float* xc = alloc<float>(Z);
  if (!big.init(Z) || !spec || !xc) { release(m); return false; }
  double el = 0, er = 0;
  for (int k = 0; k < NB; ++k) {
    spec[k] = {(float)cre[k], (float)cim[k]};
    double w = (k == 0 || k == NB - 1) ? 1.0 : 2.0;  // one-sided spectrum: Parseval weights
    el += w * pL[k];
    er += w * pR[k];
  }
  big.inverse(spec, xc);
  // inverse() scales by 1/Z; the zero-padded transform of N-point spectra needs Z / N back,
  // and the correlation at a lag is sum over bins / N, matching the energies el, er (/ N).
  double norm = sqrt_(el * er);
  long zlag = lround_(0.001 * rate * 8.0);
  double best = -1e30;
  long bestlag = 0;
  for (long lag = -zlag; lag <= zlag; ++lag) {
    long idx = lag >= 0 ? lag : Z + lag;
    double v = (double)xc[idx] * Z;
    if (v > best) { best = v; bestlag = lag; }
  }
  a->iacc = norm > 0 ? (float)clamp_(best / norm, -1.0, 1.0) : 0.0f;
  a->iacc_lag_ms = (float)(bestlag / (rate * 8.0) * 1000.0);
  release(m);
  return true;
}

}  // namespace ss
