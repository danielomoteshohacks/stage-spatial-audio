// Test material made in the browser, so there is something to hear the moment the page opens,
// with no download and nothing anyone else owns. All of it is deterministic: the same signal
// every time, so a render can be compared across settings and across versions of the engine.

export interface Cue {
  at: number;
  label: string;
}

export interface Signal {
  id: string;
  name: string;
  about: string;
  rate: number;
  left: Float32Array;
  right: Float32Array;
  cues: Cue[];
}

export const RATE = 48000;

/** Small fast generator (mulberry32) with a fixed seed. */
function rng(seed: number) {
  let s = seed >>> 0;
  return () => {
    s = (s + 0x6d2b79f5) >>> 0;
    let t = s;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

/** Pink noise (Paul Kellet's refined filter on white noise), about 1/f, roughly unit level. */
function pink(n: number, seed: number): Float32Array {
  const r = rng(seed);
  const out = new Float32Array(n);
  let b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
  for (let i = 0; i < n; i++) {
    const w = r() * 2 - 1;
    b0 = 0.99886 * b0 + w * 0.0555179;
    b1 = 0.99332 * b1 + w * 0.0750759;
    b2 = 0.969 * b2 + w * 0.153852;
    b3 = 0.8665 * b3 + w * 0.3104856;
    b4 = 0.55 * b4 + w * 0.5329522;
    b5 = -0.7616 * b5 - w * 0.016898;
    out[i] = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.11;
    b6 = w * 0.115926;
  }
  return out;
}

/** Constant-power pan gains for p in -1 (left) .. 1 (right). */
function pan(p: number): [number, number] {
  const a = ((p + 1) * Math.PI) / 4;
  return [Math.cos(a), Math.sin(a)];
}

function scaleToPeak(l: Float32Array, r: Float32Array, peakDb: number) {
  let m = 0;
  for (let i = 0; i < l.length; i++) m = Math.max(m, Math.abs(l[i]), Math.abs(r[i]));
  if (m === 0) return;
  const g = 10 ** (peakDb / 20) / m;
  for (let i = 0; i < l.length; i++) {
    l[i] *= g;
    r[i] *= g;
  }
}

/** Noise bursts walking across the stereo field, then the two awkward cases (anti-phase, uncorrelated). */
export function panWalk(rate = RATE): Signal {
  const on = 0.9, gap = 0.35;
  const steps: { label: string; l: number; r: number; mode?: "anti" | "uncorr" }[] = [
    { label: "Hard left", ...lr(-1) },
    { label: "Half left", ...lr(-0.5) },
    { label: "Centre", ...lr(0) },
    { label: "Half right", ...lr(0.5) },
    { label: "Hard right", ...lr(1) },
    { label: "Out of phase (L = -R)", l: Math.SQRT1_2, r: -Math.SQRT1_2, mode: "anti" },
    { label: "Uncorrelated (different noise each side)", l: Math.SQRT1_2, r: Math.SQRT1_2, mode: "uncorr" },
  ];
  function lr(p: number) {
    const [l, r] = pan(p);
    return { l, r };
  }
  const per = Math.round((on + gap) * rate);
  const n = per * steps.length + Math.round(0.4 * rate);
  const left = new Float32Array(n), right = new Float32Array(n);
  const a = pink(n, 11), b = pink(n, 29);
  const fade = Math.round(0.01 * rate);
  const len = Math.round(on * rate);
  const cues: Cue[] = [];
  steps.forEach((s, k) => {
    const start = Math.round(0.2 * rate) + k * per;
    cues.push({ at: start / rate, label: s.label });
    for (let i = 0; i < len; i++) {
      const env = Math.min(1, i / fade, (len - 1 - i) / fade);
      const j = start + i;
      left[j] = s.l * a[j] * env;
      right[j] = s.r * (s.mode === "uncorr" ? b[j] : a[j]) * env;
    }
  });
  scaleToPeak(left, right, -6);
  return {
    id: "pan-walk",
    name: "Pan walk",
    about: "Pink-noise bursts from hard left to hard right, then out of phase, then uncorrelated. Each should land where its label says.",
    rate,
    left,
    right,
    cues,
  };
}

/** Pink noise identical in both channels: a pure centre, for checking tonal balance. */
export function pinkCentre(rate = RATE): Signal {
  const n = Math.round(8 * rate);
  const x = pink(n, 7);
  const fade = Math.round(0.05 * rate);
  for (let i = 0; i < fade; i++) {
    x[i] *= i / fade;
    x[n - 1 - i] *= i / fade;
  }
  const left = x, right = x.slice();
  scaleToPeak(left, right, -8);
  return {
    id: "pink-centre",
    name: "Pink noise, centre",
    about: "The same noise in both channels. With the centre left as mixed, the spatial render should sound identical to the original.",
    rate,
    left,
    right,
    cues: [{ at: 0, label: "Centre" }],
  };
}

/** One cycle of a band-limited sawtooth (24 harmonics), read with linear interpolation. */
const SAW = (() => {
  const t = new Float32Array(2049);
  for (let i = 0; i < 2048; i++) {
    let s = 0;
    for (let h = 1; h <= 24; h++) s += Math.sin((2 * Math.PI * h * i) / 2048) / h;
    t[i] = s * 0.55;
  }
  t[2048] = t[0];
  return t;
})();

function saw(phase: number): number {
  const x = (phase - Math.floor(phase)) * 2048;
  const i = x | 0;
  return SAW[i] + (SAW[i + 1] - SAW[i]) * (x - i);
}

const midi = (m: number) => 440 * 2 ** ((m - 69) / 12);

/**
 * A short synthesised groove with a mixed stage: kick, bass and clap in the centre, hats left,
 * shaker right, a lead right of centre with a ping-pong echo, a wide pad and a stereo room.
 */
export function demoGroove(rate = RATE): Signal {
  const bpm = 112;
  const beat = 60 / bpm;
  const bars = 8;
  const total = bars * 4 * beat + 2.5;
  const n = Math.round(total * rate);
  const L = new Float32Array(n), R = new Float32Array(n);
  const sendL = new Float32Array(n), sendR = new Float32Array(n);
  const r = rng(3);
  const at = (t: number) => Math.round(t * rate);

  const addMono = (buf: Float32Array, start: number, src: Float32Array, g: number) => {
    for (let i = 0; i < src.length && start + i < n; i++) buf[start + i] += g * src[i];
  };
  const place = (start: number, src: Float32Array, p: number, g: number, send = 0) => {
    const [gl, gr] = pan(p);
    addMono(L, start, src, g * gl);
    addMono(R, start, src, g * gr);
    if (send) {
      addMono(sendL, start, src, send * gl);
      addMono(sendR, start, src, send * gr);
    }
  };

  // Kick: a sine falling from 130 to 48 Hz.
  const kick = new Float32Array(at(0.42));
  {
    let ph = 0;
    for (let i = 0; i < kick.length; i++) {
      const t = i / rate;
      const f = 48 + 82 * Math.exp(-t / 0.035);
      ph += f / rate;
      kick[i] = Math.sin(2 * Math.PI * ph) * Math.exp(-t / 0.16) * Math.min(1, i / 24);
    }
  }
  // Clap: band-limited noise in three quick bursts and a tail.
  const clap = new Float32Array(at(0.3));
  {
    let lp = 0, hp = 0, prev = 0;
    for (let i = 0; i < clap.length; i++) {
      const t = i / rate;
      const w = r() * 2 - 1;
      lp += 0.35 * (w - lp);
      hp = 0.92 * (hp + lp - prev);
      prev = lp;
      const env = t < 0.03 ? 0.6 + 0.4 * Math.cos((2 * Math.PI * t) / 0.01) : Math.exp(-(t - 0.03) / 0.07);
      clap[i] = hp * env * 1.4;
    }
  }
  const tick = (len: number, decay: number, bright: number) => {
    const out = new Float32Array(at(len));
    let prev = 0, hp = 0;
    for (let i = 0; i < out.length; i++) {
      const w = r() * 2 - 1;
      hp = bright * (hp + w - prev);
      prev = w;
      out[i] = hp * Math.exp(-i / rate / decay);
    }
    return out;
  };
  const hat = tick(0.06, 0.018, 0.7);
  const shaker = tick(0.12, 0.04, 0.55);

  const roots = [57, 53, 60, 55]; // A, F, C, G
  const chords = [[57, 60, 64], [53, 57, 60], [55, 60, 64], [55, 59, 62]];
  for (let bar = 0; bar < bars; bar++) {
    const t0 = bar * 4 * beat;
    const k = bar % 4;
    for (let b = 0; b < 4; b++) {
      place(at(t0 + b * beat), kick, 0, 0.75);
      if (b % 2 === 1) place(at(t0 + b * beat), clap, 0, 0.45, 0.5);
      for (let s = 0; s < 4; s++) {
        if (bar > 0) place(at(t0 + (b + s / 4) * beat), hat, -0.8, s % 2 ? 0.16 : 0.24, 0.05);
      }
      if (bar > 1) place(at(t0 + (b + 0.5) * beat), shaker, 0.8, 0.2, 0.08);
    }
    // Bass: off-beat eighths on the root, a saw through a soft decay.
    const f = midi(roots[k] - 24);
    for (let e = 0; e < 8; e++) {
      if (e % 2 === 0) continue;
      const start = at(t0 + (e / 2) * beat);
      const len = at(beat * 0.45);
      const note = new Float32Array(len);
      for (let i = 0; i < len; i++) {
        const t = i / rate;
        note[i] = (0.6 * Math.sin(2 * Math.PI * f * t) + 0.35 * saw(f * t)) * Math.exp(-t / 0.18) * Math.min(1, i / 40);
      }
      place(start, note, 0, 0.55);
    }
    // Pad: three detuned saws per note, tuned differently on each side, so the pad is wide and
    // only partly correlated, as a real stereo pad is.
    {
      const start = at(t0), len = at(4 * beat);
      for (let i = 0; i < len && start + i < n; i++) {
        const t = i / rate;
        const env = Math.min(1, t / 0.6) * Math.min(1, (4 * beat - t) / 0.3);
        let sl = 0, sr = 0;
        for (const m of chords[k]) {
          const fr = midi(m);
          sl += saw(fr * 0.997 * t + 0.1) + saw(fr * 1.004 * t + 0.4);
          sr += saw(fr * 1.003 * t + 0.7) + saw(fr * 0.995 * t + 0.2);
        }
        const g = bar < 2 ? 0 : 0.045 * env;
        L[start + i] += g * sl;
        R[start + i] += g * sr;
        sendL[start + i] += 0.5 * g * sl;
        sendR[start + i] += 0.5 * g * sr;
      }
    }
  }
  // Lead: a plucked line from bar 4, right of centre, with a ping-pong echo.
  const melody = [76, 74, 72, 74, 76, 79, 76, 74, 72, 71, 72, 74, 72, 69, 71, 72];
  const leadL = new Float32Array(n), leadR = new Float32Array(n);
  melody.forEach((m, i) => {
    const start = at(4 * 4 * beat + i * beat);
    const f = midi(m), len = at(beat * 0.9);
    const note = new Float32Array(len);
    for (let j = 0; j < len; j++) {
      const t = j / rate;
      note[j] = (Math.sin(2 * Math.PI * f * t) + 0.3 * Math.sin(4 * Math.PI * f * t)) * Math.exp(-t / 0.25) * Math.min(1, j / 30);
    }
    const [gl, gr] = pan(0.45);
    addMono(leadL, start, note, 0.22 * gl);
    addMono(leadR, start, note, 0.22 * gr);
  });
  {
    // Dotted-eighth echo alternating sides.
    const d = at(beat * 0.75);
    for (let i = 0; i < n; i++) {
      if (i >= d) {
        // Both read the other side's past, which already holds its own echoes: a decaying bounce.
        const fromL = leadL[i - d], fromR = leadR[i - d];
        leadR[i] += 0.45 * fromL;
        leadL[i] += 0.45 * fromR;
      }
      L[i] += leadL[i];
      R[i] += leadR[i];
      sendL[i] += 0.4 * leadL[i];
      sendR[i] += 0.4 * leadR[i];
    }
  }
  // Room: a Schroeder reverb per side with different comb lengths, so its two sides are
  // uncorrelated, which is what makes a room sound like a room rather than a second centre.
  const room = (input: Float32Array, combs: number[], g: number) => {
    const out = new Float32Array(n);
    for (const c of combs) {
      const len = Math.round((c * rate) / 1000);
      const buf = new Float32Array(len);
      let p = 0, lp = 0;
      for (let i = 0; i < n; i++) {
        const y = buf[p];
        lp = 0.7 * y + 0.3 * lp;
        buf[p] = input[i] + 0.8 * lp;
        p = (p + 1) % len;
        out[i] += y / combs.length;
      }
    }
    for (const a of [5.0, 1.7]) {
      const len = Math.round((a * rate) / 1000);
      const buf = new Float32Array(len);
      let p = 0;
      for (let i = 0; i < n; i++) {
        const z = buf[p];
        const y = -0.7 * out[i] + z;
        buf[p] = out[i] + 0.7 * y;
        out[i] = y;
        p = (p + 1) % len;
      }
    }
    for (let i = 0; i < n; i++) out[i] *= g;
    return out;
  };
  const wetL = room(sendL, [29.7, 37.1, 41.1, 43.7], 0.9);
  const wetR = room(sendR, [31.3, 35.9, 40.3, 45.1], 0.9);
  for (let i = 0; i < n; i++) {
    L[i] += wetL[i];
    R[i] += wetR[i];
  }
  // Short fade at the end so the room tail does not stop on a cliff.
  const fade = at(1.5);
  for (let i = 0; i < fade; i++) {
    const g = i / fade;
    L[n - 1 - i] *= g;
    R[n - 1 - i] *= g;
  }
  scaleToPeak(L, R, -3);
  return {
    id: "demo-groove",
    name: "Demo groove",
    about: "A synthesised mix: kick, bass and clap in the centre, hats left, shaker right, a lead right of centre with a ping-pong echo, a wide pad and a stereo room.",
    rate,
    left: L,
    right: R,
    cues: [
      { at: 0, label: "Kick and clap (centre)" },
      { at: 4 * beat, label: "Hats join, left" },
      { at: 8 * beat, label: "Shaker right, wide pad" },
      { at: 16 * beat, label: "Lead, right of centre, echo bouncing" },
    ],
  };
}

export const SIGNALS: { id: string; name: string; make: () => Signal }[] = [
  { id: "demo-groove", name: "Demo groove", make: demoGroove },
  { id: "pan-walk", name: "Pan walk", make: panWalk },
  { id: "pink-centre", name: "Pink noise, centre", make: pinkCentre },
];
