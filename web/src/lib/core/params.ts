// The render settings, in the order the engine reads them (RenderParams in core/src/render.hpp).
// Ranges match what the engine clamps to, so a slider can never ask for something it ignores.

export interface Params {
  /** Bass below this stays exactly as mixed, in both ears (Hz). 0 turns the bypass off. */
  crossoverHz: number;
  /** Where hard-panned content lands, degrees either side of straight ahead. */
  stageDeg: number;
  /** 0: the centre (vocal, bass, kick) stays as mixed. 1: it goes through the head filter at 0 degrees. */
  centreMode: 0 | 1;
  /** Share of the uncorrelated side content (reverb, room) moved round towards the back, 0..1. */
  ambience: number;
  /** Where that ambience lands, degrees either side. */
  ambienceDeg: number;
  /** Never narrower than the record: lifts the sides per band where the head filters narrow it. */
  widthMatch: boolean;
  /** Keep the record's band levels: undoes the head filters' colour, third-octave by third-octave. */
  timbreMatch: boolean;
  /** Same integrated loudness (BS.1770) as the record. */
  loudnessMatch: boolean;
  /** True-peak ceiling of the output, dBTP. */
  ceilingDb: number;
  /** 0..1: a stricter test for what counts as centre, sending more to the sides. */
  centreStrict: number;
}

export const DEFAULTS: Readonly<Params> = Object.freeze({
  crossoverHz: 120,
  stageDeg: 30,
  centreMode: 0,
  ambience: 0.5,
  ambienceDeg: 110,
  widthMatch: true,
  timbreMatch: true,
  loudnessMatch: true,
  ceilingDb: -1,
  centreStrict: 0,
});

export interface Range {
  min: number;
  max: number;
  step: number;
}

export const RANGES = {
  crossoverHz: { min: 0, max: 300, step: 10 },
  stageDeg: { min: 5, max: 90, step: 1 },
  ambience: { min: 0, max: 1, step: 0.05 },
  ambienceDeg: { min: 30, max: 180, step: 5 },
  ceilingDb: { min: -6, max: 0, step: 0.1 },
  centreStrict: { min: 0, max: 1, step: 0.2 },
} as const satisfies Partial<Record<keyof Params, Range>>;

const clamp = (v: number, r: Range) => Math.min(r.max, Math.max(r.min, Number.isFinite(v) ? v : r.min));

/** Any object, from a link or old storage, made into valid settings: unknown keys dropped, numbers clamped. */
export function sanitise(input: unknown): Params {
  const o = (input && typeof input === "object" ? input : {}) as Record<string, unknown>;
  const num = (k: keyof typeof RANGES) => (typeof o[k] === "number" ? clamp(o[k] as number, RANGES[k]) : DEFAULTS[k]);
  const bool = (k: "widthMatch" | "timbreMatch" | "loudnessMatch") => (typeof o[k] === "boolean" ? (o[k] as boolean) : DEFAULTS[k]);
  return {
    crossoverHz: num("crossoverHz"),
    stageDeg: num("stageDeg"),
    centreMode: o.centreMode === 1 ? 1 : 0,
    ambience: num("ambience"),
    ambienceDeg: num("ambienceDeg"),
    widthMatch: bool("widthMatch"),
    timbreMatch: bool("timbreMatch"),
    loudnessMatch: bool("loudnessMatch"),
    ceilingDb: num("ceilingDb"),
    centreStrict: num("centreStrict"),
  };
}

/** The settings as the engine's float array. */
export function paramArray(p: Params): Float32Array {
  return new Float32Array([
    p.crossoverHz,
    p.stageDeg,
    p.centreMode,
    p.ambience,
    p.ambienceDeg,
    p.widthMatch ? 1 : 0,
    p.timbreMatch ? 1 : 0,
    p.loudnessMatch ? 1 : 0,
    p.ceilingDb,
    p.centreStrict,
  ]);
}

export function sameParams(a: Params, b: Params): boolean {
  return (Object.keys(DEFAULTS) as (keyof Params)[]).every((k) => a[k] === b[k]);
}

const KEY = "soundstage.params";

export function loadParams(): Params {
  try {
    return sanitise(JSON.parse(localStorage.getItem(KEY) ?? "{}"));
  } catch {
    return { ...DEFAULTS };
  }
}

export function saveParams(p: Params): void {
  try {
    localStorage.setItem(KEY, JSON.stringify(p));
  } catch {
    // Private windows can refuse storage; the settings then last for this visit.
  }
}
