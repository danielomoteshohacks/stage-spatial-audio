// Stereo to binaural: the upmix renderer.
//
// The signal path, per short-time Fourier frame (2048 points, hop 512, square-root Hann):
//
//   1. Bass bypass. Below the crossover (120 Hz by default) the record is passed through
//      untouched: bass is not localised by the ear, and head filters there only cost level and
//      phase. The split is a zero-phase pair of weights that sum to exactly one, so nothing is
//      lost at the crossover: w_low = 1 / (1 + (f / fc)^8), w_high = 1 - w_low.
//   2. Centre and sides (Avendano and Jot, "A frequency-domain approach to multichannel upmix",
//      JAES 52(7/8), 2004). Per bin, with auto and cross spectra smoothed over about 40 ms,
//      psi = 2 |S_LR| / (S_LL + S_RR) is 1 for content panned to the middle and 0 for content in
//      one channel. Centre C = psi^3 (L + R) / 2; sides L - C and R - C. The sum is exact:
//      C + side_L = L and C + side_R = R, so nothing is added or removed.
//   3. Ambience. The part of each side that is incoherent between the channels (coherence
//      phi = |S_LR| / sqrt(S_LL S_RR) near 0: reverb tails, room tone, wide pads) can be moved
//      further round the head. The share sent there is ambience * (1 - phi); the rest stays with
//      the direct side. The two shares are amplitude weights that sum to one, because they are
//      coherent copies that add in amplitude at each ear (decision 0006).
//   4. Placement. The sides go through measured head filters at +/- stage degrees (30 is a
//      standard stereo triangle, wider opens the stage), the ambience at +/- ambience degrees.
//      The centre is kept as the record has it, the same at both ears (decision 0032: a dummy
//      head's frontal response colours the lead vocal and often places it inside the head), or,
//      if asked, goes through the head filter at 0 degrees.
//   5. Width and timbre. A first pass measures, per third-octave band, the side-to-mid energy
//      and the total energy of the record and of the render. The second pass lifts or cuts the
//      render's side signal so it is never narrower than the record (decision 0031: at most
//      +9 dB, -6 dB), then sets each band's level to the record's (at most +/-6 dB), so the
//      render keeps the record's tonal balance. Both are smooth static curves.
//   6. Loudness and peaks. The render is scaled to the record's integrated loudness (BS.1770)
//      and limited to -1 dB true peak.
#pragma once
#include "hrtf.hpp"
#include "loudness.hpp"

namespace ss {

struct RenderParams {
  float crossover_hz = 120.0f;  // 0 turns the bass bypass off
  float stage_deg = 30.0f;      // where hard-panned content lands
  float centre_mode = 0.0f;     // 0: as the record (flat), 1: through the head filter at 0 deg
  float ambience = 0.5f;        // share of incoherent side content moved round the head, 0..1
  float ambience_deg = 110.0f;
  float width_match = 1.0f;     // 1: never narrower than the record
  float timbre_match = 1.0f;    // 1: keep the record's band levels
  float loudness_match = 1.0f;  // 1: same integrated loudness as the record
  float ceiling_db = -1.0f;     // true-peak ceiling of the output
  float centre_width = 0.0f;    // 0..1: a stricter centre (psi exponent 3 up to 8), more to the sides
};

struct RenderReport {
  float done = 0.0f;
  float lufs_in = 0.0f, lufs_out = 0.0f, gain_db = 0.0f, limiter_db = 0.0f;
  float true_peak_db = 0.0f;
  float max_side_lift_db = 0.0f, mean_side_lift_db = 0.0f;
  float max_eq_db = 0.0f, min_eq_db = 0.0f;
  float error = 0.0f;  // 1: out of memory
};

constexpr int kN = 2048;
constexpr int kHop = 512;
constexpr int kBins = kN / 2 + 1;
constexpr int kMaxBands = 40;

struct Renderer {
  RenderParams p;
  RenderReport rep;
  const float* in_l = nullptr;
  const float* in_r = nullptr;
  float* out_l = nullptr;
  float* out_r = nullptr;
  long n = 0;
  double rate = 48000.0;
  RealFft fft;
  float* window = nullptr;
  float* w_low = nullptr;
  float* frame = nullptr;
  Cpx *X_l = nullptr, *X_r = nullptr, *Y_l = nullptr, *Y_r = nullptr;
  float *s_ll = nullptr, *s_rr = nullptr;
  Cpx* s_lr = nullptr;
  EarPair side_l, side_r, amb_l, amb_r, front;
  float centre_gain = 1.0f;
  double smooth_a = 0.0;
  int psi_exp = 3;
  // Per band accumulators and the resulting per-bin correction curves.
  int bands = 0;
  double band_lo[kMaxBands], band_hi[kMaxBands], band_fc[kMaxBands];
  double acc_o_mid[kMaxBands], acc_o_side[kMaxBands], acc_o_tot[kMaxBands];
  double acc_r_mid[kMaxBands], acc_r_side[kMaxBands];
  int* bin_band = nullptr;
  float* side_gain = nullptr;
  float* eq_gain = nullptr;
  long frames = 0, pos = 0;
  int pass = 0;  // 0: measure, 1: render, 2: finished

  long frame_count() const {
    long left = kN - kHop;
    long total = left + n + (kN - kHop);
    long f = (total - kN + kHop - 1) / kHop + 1;
    return f < 1 ? 1 : f;
  }

  bool init(const HrtfTable& table) {
    if (!fft.init(kN)) return false;
    window = alloc<float>(kN);
    w_low = alloc<float>(kBins);
    frame = alloc<float>(kN);
    X_l = alloc<Cpx>(kBins); X_r = alloc<Cpx>(kBins);
    Y_l = alloc<Cpx>(kBins); Y_r = alloc<Cpx>(kBins);
    s_ll = alloc<float>(kBins); s_rr = alloc<float>(kBins); s_lr = alloc<Cpx>(kBins);
    bin_band = alloc<int>(kBins);
    side_gain = alloc<float>(kBins);
    eq_gain = alloc<float>(kBins);
    if (!window || !w_low || !frame || !X_l || !X_r || !Y_l || !Y_r || !s_ll || !s_rr || !s_lr ||
        !bin_band || !side_gain || !eq_gain)
      return false;
    for (int i = 0; i < kN; ++i)  // periodic: its square overlap-adds to a constant
      window[i] = (float)sqrt_(0.5 - 0.5 * cos_(kTwoPi * i / kN));
    for (int k = 0; k < kBins; ++k) {
      double f = k * rate / kN;
      double wl = p.crossover_hz > 0.0f ? 1.0 / (1.0 + pow_(f / p.crossover_hz, 8.0)) : 0.0;
      w_low[k] = (float)wl;
      side_gain[k] = 1.0f;
      eq_gain[k] = 1.0f;
    }
    double stage = clamp_(p.stage_deg, 5.0, 90.0);
    double amb = clamp_(p.ambience_deg, 30.0, 180.0);
    side_l = make_ear_pair(table, fft, rate, stage);    // SOFA convention: positive is left
    side_r = make_ear_pair(table, fft, rate, -stage);
    amb_l = make_ear_pair(table, fft, rate, amb);
    amb_r = make_ear_pair(table, fft, rate, -amb);
    front = make_ear_pair(table, fft, rate, 0.0);
    if (!side_l.l || !side_r.l || !amb_l.l || !amb_r.l || !front.l) return false;
    // The flat centre gets the frontal head filter's mean energy over 200 Hz to 8 kHz, so it
    // sits at the same level relative to the sides as a source rendered straight ahead would.
    double e = 0.0;
    int cnt = 0;
    for (int k = 0; k < kBins; ++k) {
      double f = k * rate / kN;
      if (f < 200.0 || f > 8000.0) continue;
      e += 0.5 * (cnorm(front.l[k]) + cnorm(front.r[k]));
      ++cnt;
    }
    centre_gain = cnt ? (float)sqrt_(e / cnt) : 1.0f;
    smooth_a = exp_(-(double)kHop / (0.04 * rate));
    psi_exp = 3 + (int)lround_(5.0 * clamp_(p.centre_width, 0.0, 1.0));
    // Third-octave bands from 100 Hz to 16 kHz (or 0.45 of the rate if lower).
    double top = min_(16000.0, 0.45 * rate);
    bands = 0;
    for (int i = -10; i <= 13 && bands < kMaxBands; ++i) {
      double fc = 1000.0 * pow_(2.0, i / 3.0);
      if (fc > top) break;
      band_fc[bands] = fc;
      band_lo[bands] = fc * pow_(2.0, -1.0 / 6.0);
      band_hi[bands] = fc * pow_(2.0, 1.0 / 6.0);
      ++bands;
    }
    for (int k = 0; k < kBins; ++k) {
      double f = k * rate / kN;
      int b = -1;
      for (int j = 0; j < bands; ++j)
        if (f >= band_lo[j] && f < band_hi[j]) { b = j; break; }
      bin_band[k] = b;
    }
    for (int j = 0; j < bands; ++j)
      acc_o_mid[j] = acc_o_side[j] = acc_o_tot[j] = acc_r_mid[j] = acc_r_side[j] = 0.0;
    frames = frame_count();
    return true;
  }

  void reset_stats() {
    for (int k = 0; k < kBins; ++k) {
      s_ll[k] = s_rr[k] = 0.0f;
      s_lr[k] = {0.0f, 0.0f};
    }
  }

  void load(const float* x, long start) {
    for (int i = 0; i < kN; ++i) {
      long t = start + i;
      frame[i] = (t >= 0 && t < n) ? x[t] * window[i] : 0.0f;
    }
  }

  // One frame of steps 1 to 4. Leaves the upper-band render in Y and returns it unscaled by
  // the correction curves (which pass 1 applies).
  void process_frame(long f) {
    long start = f * kHop - (kN - kHop);
    load(in_l, start);
    fft.forward(frame, X_l);
    load(in_r, start);
    fft.forward(frame, X_r);
    const float a = (float)smooth_a, b = 1.0f - (float)smooth_a;
    const bool hrtf_centre = p.centre_mode >= 0.5f;
    const float amb = (float)clamp_(p.ambience, 0.0, 1.0);
    for (int k = 0; k < kBins; ++k) {
      Cpx L = X_l[k], R = X_r[k];
      s_ll[k] = a * s_ll[k] + b * cnorm(L);
      s_rr[k] = a * s_rr[k] + b * cnorm(R);
      Cpx lr = cmulc(L, R);
      s_lr[k] = {a * s_lr[k].re + b * lr.re, a * s_lr[k].im + b * lr.im};
      float cross = sqrtf_(cnorm(s_lr[k]));
      float sum = s_ll[k] + s_rr[k];
      float psi = sum > 1e-30f ? 2.0f * cross / sum : 0.0f;
      if (psi > 1.0f) psi = 1.0f;
      float mask = psi;  // psi^psi_exp by repeated products: no exp/log in the inner loop
      for (int e = 1; e < psi_exp; ++e) mask *= psi;
      float prod = s_ll[k] * s_rr[k];
      float phi = prod > 1e-30f ? cross / sqrtf_(prod) : 0.0f;
      if (phi > 1.0f) phi = 1.0f;
      Cpx C = cscale(cadd(L, R), 0.5f * mask);
      Cpx sl = csub(L, C), sr = csub(R, C);
      float g_amb = amb * (1.0f - phi);
      float g_dir = 1.0f - g_amb;
      Cpx dl = cscale(sl, g_dir), dr = cscale(sr, g_dir);
      Cpx al = cscale(sl, g_amb), ar = cscale(sr, g_amb);
      Cpx yl, yr;
      if (hrtf_centre) {
        yl = cmul(C, front.l[k]);
        yr = cmul(C, front.r[k]);
      } else {
        yl = cscale(C, centre_gain);
        yr = yl;
      }
      yl = cadd(yl, cadd(cadd(cmul(dl, side_l.l[k]), cmul(dr, side_r.l[k])),
                         cadd(cmul(al, amb_l.l[k]), cmul(ar, amb_r.l[k]))));
      yr = cadd(yr, cadd(cadd(cmul(dl, side_l.r[k]), cmul(dr, side_r.r[k])),
                         cadd(cmul(al, amb_l.r[k]), cmul(ar, amb_r.r[k]))));
      float wh = 1.0f - w_low[k];
      Y_l[k] = cscale(yl, wh);
      Y_r[k] = cscale(yr, wh);
    }
  }

  void measure_frame(long f) {
    process_frame(f);
    for (int k = 0; k < kBins; ++k) {
      int bnd = bin_band[k];
      if (bnd < 0) continue;
      float wh = 1.0f - w_low[k];
      Cpx L = cscale(X_l[k], wh), R = cscale(X_r[k], wh);
      acc_o_mid[bnd] += 0.25 * cnorm(cadd(L, R));
      acc_o_side[bnd] += 0.25 * cnorm(csub(L, R));
      acc_o_tot[bnd] += cnorm(L) + cnorm(R);
      acc_r_mid[bnd] += 0.25 * cnorm(cadd(Y_l[k], Y_r[k]));
      acc_r_side[bnd] += 0.25 * cnorm(csub(Y_l[k], Y_r[k]));
    }
  }

  // Interpolates a per-band dB curve onto the bins, linear in log frequency, held at the ends.
  void curve_to_bins(const double* db, float* out) {
    for (int k = 0; k < kBins; ++k) {
      double f = k * rate / kN;
      double v;
      if (bands == 0) v = 0.0;
      else if (f <= band_fc[0]) v = db[0];
      else if (f >= band_fc[bands - 1]) v = db[bands - 1];
      else {
        int j = 0;
        while (j + 1 < bands && band_fc[j + 1] < f) ++j;
        double t = (log_(f) - log_(band_fc[j])) / (log_(band_fc[j + 1]) - log_(band_fc[j]));
        v = (1.0 - t) * db[j] + t * db[j + 1];
      }
      out[k] = (float)db_to_gain(v);
    }
  }

  static void smooth3(double* v, int count) {
    double prev = v[0];
    for (int j = 0; j < count; ++j) {
      double next = j + 1 < count ? v[j + 1] : v[j];
      double cur = v[j];
      v[j] = (prev + cur + next) / 3.0;
      prev = cur;
    }
  }

  void make_corrections() {
    double maxo = 0.0;
    for (int j = 0; j < bands; ++j) maxo = max_(maxo, acc_o_tot[j]);
    double width_db[kMaxBands], eq_db[kMaxBands];
    for (int j = 0; j < bands; ++j) {
      bool ok = acc_o_tot[j] > maxo * 1e-6 && acc_r_mid[j] > 0.0 && acc_r_side[j] > 0.0 &&
                acc_o_mid[j] > 0.0 && acc_o_side[j] > 0.0;
      width_db[j] = 0.0;
      if (ok && p.width_match >= 0.5f) {
        double want = power_to_db((acc_o_side[j] / acc_o_mid[j]) / (acc_r_side[j] / acc_r_mid[j]));
        width_db[j] = clamp_(want, -6.0, 9.0);
      }
    }
    smooth3(width_db, bands);
    double maxlift = -1e9, meanlift = 0.0;
    for (int j = 0; j < bands; ++j) {
      maxlift = max_(maxlift, width_db[j]);
      meanlift += width_db[j] / (bands ? bands : 1);
      // Render power after the width gain: |Y_l|^2 + |Y_r|^2 = 2 (|M|^2 + |S|^2) exactly.
      double g2 = db_to_gain(2.0 * width_db[j]);
      double r_tot = 2.0 * (acc_r_mid[j] + g2 * acc_r_side[j]);
      bool ok = acc_o_tot[j] > maxo * 1e-6 && r_tot > 0.0;
      eq_db[j] = (ok && p.timbre_match >= 0.5f) ? clamp_(power_to_db(acc_o_tot[j] / r_tot), -6.0, 6.0) : 0.0;
    }
    smooth3(eq_db, bands);
    double emax = -1e9, emin = 1e9;
    for (int j = 0; j < bands; ++j) { emax = max_(emax, eq_db[j]); emin = min_(emin, eq_db[j]); }
    curve_to_bins(width_db, side_gain);
    curve_to_bins(eq_db, eq_gain);
    rep.max_side_lift_db = bands ? (float)maxlift : 0.0f;
    rep.mean_side_lift_db = (float)meanlift;
    rep.max_eq_db = bands ? (float)emax : 0.0f;
    rep.min_eq_db = bands ? (float)emin : 0.0f;
  }

  void render_frame(long f) {
    process_frame(f);
    for (int k = 0; k < kBins; ++k) {
      Cpx M = cscale(cadd(Y_l[k], Y_r[k]), 0.5f);
      Cpx S = cscale(csub(Y_l[k], Y_r[k]), 0.5f * side_gain[k]);
      float g = eq_gain[k];
      Cpx yl = cscale(cadd(M, S), g), yr = cscale(csub(M, S), g);
      Y_l[k] = cadd(yl, cscale(X_l[k], w_low[k]));
      Y_r[k] = cadd(yr, cscale(X_r[k], w_low[k]));
    }
    long start = f * kHop - (kN - kHop);
    // Analysis and synthesis windows are both square-root Hann; their product (Hann) overlap-
    // adds to 2 at a hop of a quarter frame, hence the 0.5.
    fft.inverse(Y_l, frame);
    for (int i = 0; i < kN; ++i) {
      long t = start + i;
      if (t >= 0 && t < n) out_l[t] += 0.5f * frame[i] * window[i];
    }
    fft.inverse(Y_r, frame);
    for (int i = 0; i < kN; ++i) {
      long t = start + i;
      if (t >= 0 && t < n) out_r[t] += 0.5f * frame[i] * window[i];
    }
  }

  void finish() {
    const float* in[2] = {in_l, in_r};
    const float* out[2] = {out_l, out_r};
    LoudnessReport li = loudness(in, 2, n, rate);
    LoudnessReport lo = loudness(out, 2, n, rate);
    rep.lufs_in = (float)li.integrated;
    double gain_db = 0.0;
    if (p.loudness_match >= 0.5f && li.integrated > -1e8 && lo.integrated > -1e8)
      gain_db = clamp_(li.integrated - lo.integrated, -12.0, 12.0);
    float g = (float)db_to_gain(gain_db);
    for (long i = 0; i < n; ++i) { out_l[i] *= g; out_r[i] *= g; }
    rep.gain_db = (float)gain_db;
    // The limiter works on sample peaks; aiming 0.5 dB under the true-peak ceiling leaves room
    // for the inter-sample overshoot of music at 44.1 and 48 kHz. The true peak is then measured.
    // A signal with sharp edges (a square wave, a clipped master) can overshoot by more, so the
    // true peak is measured and the limiter run again, lower by the excess, until it is under.
    double target = p.ceiling_db - 0.5;
    double deepest = 0.0, tp = 0.0;
    for (int round = 0; round < 4; ++round) {
      deepest = min_(deepest, limit_peaks(out_l, out_r, n, rate, target));
      tp = max_(true_peak(out_l, n, rate), true_peak(out_r, n, rate));
      double over = (tp > 0.0 ? gain_to_db(tp) : -200.0) - p.ceiling_db;
      if (over <= 0.0) break;
      target -= over + 0.05;
    }
    rep.limiter_db = (float)deepest;
    rep.true_peak_db = tp > 0.0 ? (float)gain_to_db(tp) : -200.0f;
    LoudnessReport lf = loudness(out, 2, n, rate);
    rep.lufs_out = (float)lf.integrated;
  }

  // Runs up to `budget` frames; returns progress in [0, 1]. Pass 0 measures, pass 1 renders.
  float step(long budget) {
    while (budget-- > 0 && pass < 2) {
      if (pos == 0) reset_stats();
      if (pass == 0) measure_frame(pos);
      else render_frame(pos);
      if (++pos >= frames) {
        pos = 0;
        if (pass == 0) make_corrections();
        else finish();
        ++pass;
      }
    }
    rep.done = pass >= 2 ? 1.0f : (float)((pass * frames + pos) / (2.0 * frames));
    if (pass >= 2) rep.done = 1.0f;
    return rep.done;
  }
};

}  // namespace ss
