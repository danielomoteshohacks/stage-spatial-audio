// The analysis the core returns (struct Analysis in core/src/analysis.hpp), as named fields.

export const BANDS = 30;
/** Short-term ITD histogram: bins of 0.05 ms centred on -0.8 .. +0.8 ms. */
export const ITD_BINS = 33;
export const ITD_STEP_MS = 0.05;

export interface Analysis {
  /** Integrated loudness, LUFS (BS.1770-4 gating). -Infinity for silence. */
  lufs: number;
  momentaryMax: number;
  shortTermMax: number;
  /** Loudness range, LU (EBU Tech 3342). */
  lra: number;
  /** Oversampled peak over both channels, dBTP. */
  truePeakDb: number;
  peakLDb: number;
  peakRDb: number;
  rmsLDb: number;
  rmsRDb: number;
  dcL: number;
  dcR: number;
  /** Samples at or above full scale, both channels. */
  clipped: number;
  /** Pearson correlation of left and right over the whole file. */
  correlation: number;
  /** Side energy relative to mid energy, dB: how wide the mix is. */
  sideMidDb: number;
  /** How much quieter the mono fold-down is than the stereo, LU. Infinity when it cancels. */
  monoLossLu: number;
  /** Peak of the interaural cross-correlation within +-1 ms (0..1). */
  iacc: number;
  /** Where that peak is, ms; positive when the right channel is later (sound from the left). */
  iaccLagMs: number;
  /** Third-octave band centres, Hz, and per-band levels (dB re full scale) and cues. */
  fc: number[];
  levelL: number[];
  levelR: number[];
  levelMid: number[];
  levelSide: number[];
  /** Left minus right level per band, dB. */
  ild: number[];
  /** Magnitude-squared coherence of left and right per band, 0..1. */
  coherence: number[];
  /** RMS of the short-term interaural time difference over coherent frames, ms (200 Hz to 1.6 kHz). */
  itdSpreadMs: number;
  /** Share of that band's energy in frames with a clear time difference, 0..1. */
  itdCoherent: number;
  /** Share of the counted energy at each time difference (ITD_BINS bins, sum 1). */
  itdHist: number[];
}

const floor = (v: number) => (v <= -199 ? -Infinity : v);

export function parseAnalysis(a: Float32Array): Analysis {
  const n = Math.min(BANDS, Math.max(0, Math.round(a[17])));
  const band = (k: number) => Array.from(a.subarray(18 + k * BANDS, 18 + k * BANDS + n));
  return {
    lufs: floor(a[0]),
    momentaryMax: floor(a[1]),
    shortTermMax: floor(a[2]),
    lra: a[3],
    truePeakDb: floor(a[4]),
    peakLDb: floor(a[5]),
    peakRDb: floor(a[6]),
    rmsLDb: floor(a[7]),
    rmsRDb: floor(a[8]),
    dcL: a[9],
    dcR: a[10],
    clipped: a[11],
    correlation: a[12],
    sideMidDb: floor(a[13]),
    monoLossLu: a[14] >= 98 ? Infinity : a[14],
    iacc: a[15],
    iaccLagMs: a[16],
    fc: band(0),
    levelL: band(1).map(floor),
    levelR: band(2).map(floor),
    levelMid: band(3).map(floor),
    levelSide: band(4).map(floor),
    ild: band(5),
    coherence: band(6),
    itdSpreadMs: a[18 + 7 * BANDS],
    itdCoherent: a[19 + 7 * BANDS],
    itdHist: Array.from(a.subarray(20 + 7 * BANDS, 20 + 7 * BANDS + ITD_BINS)),
  };
}
