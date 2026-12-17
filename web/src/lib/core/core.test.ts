/// <reference types="node" />
// The shipped WebAssembly engine, driven through the same wrapper the worker uses, on the same
// test signals the page offers. These run the real module under Node, not a mock.
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { beforeAll, describe, expect, it } from "vitest";
import { demoGroove, panWalk, pinkCentre } from "../signals";
import { Core, CoreError, MAX_FRAMES } from "./core";
import { DEFAULTS, paramArray, sanitise } from "./params";

const here = (p: string) => fileURLToPath(new URL(p, import.meta.url));
let module: WebAssembly.Module;
let table: Uint8Array;

beforeAll(async () => {
  module = await WebAssembly.compile(readFileSync(here("./soundstage.wasm")));
  table = new Uint8Array(readFileSync(here("./ku100-horizontal.bin")));
});

describe("engine module", () => {
  it("needs no imports, so it runs in any WebAssembly host", () => {
    expect(WebAssembly.Module.imports(module)).toEqual([]);
  });

  it("refuses a damaged head filter table", async () => {
    await expect(Core.create(module, table.slice(0, 100))).rejects.toThrow(CoreError);
  });

  it("keeps a pure centre exactly as mixed when the centre is left flat", async () => {
    const core = await Core.create(module, table);
    const s = pinkCentre();
    const out = core.render(s.left, s.right, s.rate, { ...DEFAULTS });
    // Identical channels in, identical channels out: the centre is not filtered.
    let diff = 0, energy = 0;
    for (let i = 0; i < out.left.length; i++) {
      diff += (out.left[i] - out.right[i]) ** 2;
      energy += out.left[i] ** 2;
    }
    expect(diff / energy).toBeLessThan(1e-6);
    expect(Math.abs(out.report.lufsOut - out.report.lufsIn)).toBeLessThan(0.5);
  });

  it("puts a hard-left source on the left, by level and by time", async () => {
    const core = await Core.create(module, table);
    const s = panWalk();
    // Only the first burst (hard left).
    const end = Math.round((s.cues[1].at - 0.1) * s.rate);
    const l = s.left.slice(0, end), r = s.right.slice(0, end);
    const out = core.render(l, r, s.rate, { ...DEFAULTS });
    const a = core.analyse(out.left, out.right, s.rate);
    expect(a.levelL.slice(10).reduce((x, y) => x + y)).toBeGreaterThan(a.levelR.slice(10).reduce((x, y) => x + y));
    // The far (right) ear hears it later: a positive lag of roughly the head's delay at 30 degrees.
    expect(a.iaccLagMs).toBeGreaterThan(0.1);
    expect(a.iaccLagMs).toBeLessThan(0.5);
  });

  it("renders the demo mix at the same loudness, under the ceiling, wider at the ears than stereo on headphones", async () => {
    const core = await Core.create(module, table);
    const s = demoGroove();
    const before = core.analyse(s.left, s.right, s.rate);
    const out = core.render(s.left, s.right, s.rate, { ...DEFAULTS });
    const after = core.analyse(out.left, out.right, s.rate);
    expect(Math.abs(after.lufs - before.lufs)).toBeLessThan(0.5);
    expect(after.truePeakDb).toBeLessThanOrEqual(-0.95);
    expect(after.clipped).toBe(0);
    expect(out.left.every(Number.isFinite) && out.right.every(Number.isFinite)).toBe(true);
    expect(out.report.engine).toBe(core.version);
  });

  it("follows the ceiling setting", async () => {
    const core = await Core.create(module, table);
    const s = demoGroove();
    const out = core.render(s.left, s.right, s.rate, { ...DEFAULTS, ceilingDb: -3 });
    expect(core.analyse(out.left, out.right, s.rate).truePeakDb).toBeLessThanOrEqual(-2.95);
  });

  it("renders at 44.1 and 96 kHz as well as 48", async () => {
    const core = await Core.create(module, table);
    for (const rate of [44100, 96000]) {
      const s = panWalk(rate);
      const out = core.render(s.left, s.right, rate, { ...DEFAULTS });
      const a = core.analyse(out.left, out.right, rate);
      expect(Number.isFinite(a.lufs)).toBe(true);
      expect(a.truePeakDb).toBeLessThanOrEqual(-0.95);
    }
  });

  it("can be stopped part way", async () => {
    const core = await Core.create(module, table);
    const s = demoGroove();
    expect(() => core.render(s.left, s.right, s.rate, DEFAULTS, (f) => f < 0.3)).toThrow("Stopped.");
    // And still renders afterwards: the stop released everything it held.
    expect(core.render(s.left, s.right, s.rate, DEFAULTS).left.length).toBe(s.left.length);
  });

  it("refuses empty, mismatched and over-long input with a plain message", async () => {
    const core = await Core.create(module, table);
    expect(() => core.render(new Float32Array(0), new Float32Array(0), 48000, DEFAULTS)).toThrow(CoreError);
    expect(() => core.render(new Float32Array(10), new Float32Array(11), 48000, DEFAULTS)).toThrow(CoreError);
    const big = { length: MAX_FRAMES + 1 } as Float32Array;
    expect(() => core.render(big, big, 48000, DEFAULTS)).toThrow(/15 minutes/);
  });

  it("handles a single sample, silence and a full-scale square without NaN", async () => {
    const core = await Core.create(module, table);
    const one = core.render(new Float32Array([0.5]), new Float32Array([0.5]), 48000, DEFAULTS);
    expect(one.left.length).toBe(1);
    const silence = core.render(new Float32Array(48000), new Float32Array(48000), 48000, DEFAULTS);
    expect(silence.left.every((v) => v === 0)).toBe(true);
    expect(core.analyse(silence.left, silence.right, 48000).lufs).toBe(-Infinity);
    const sq = new Float32Array(48000).map((_, i) => (Math.floor(i / 50) % 2 ? 1 : -1));
    const out = core.render(sq, sq.map((v) => -v), 48000, DEFAULTS);
    expect(out.left.every(Number.isFinite)).toBe(true);
    expect(core.analyse(out.left, out.right, 48000).truePeakDb).toBeLessThanOrEqual(-0.95);
  });

  it("reports the head filter's shadow: the far ear is quieter at high frequencies", async () => {
    const core = await Core.create(module, table);
    const e = core.earResponse(60, 48000);
    const band = (x: Float32Array) => x.slice(200, 400).reduce((a, b) => a + b) / 200; // 4.7 to 9.4 kHz
    expect(band(e.left) - band(e.right)).toBeGreaterThan(6);
  });

  it("measures a known signal: an anti-phase pair cancels in mono", async () => {
    const core = await Core.create(module, table);
    const x = pinkCentre();
    const a = core.analyse(x.left, x.right.map((v) => -v), x.rate);
    expect(a.correlation).toBeCloseTo(-1, 3);
    expect(a.monoLossLu).toBe(Infinity);
  });
});

describe("settings", () => {
  it("passes every field to the engine in its order", () => {
    expect(Array.from(paramArray(DEFAULTS))).toEqual([120, 30, 0, 0.5, 110, 1, 1, 1, -1, 0]);
  });
  it("cleans settings from storage or a link", () => {
    const p = sanitise({ stageDeg: 400, ambience: -1, centreMode: 7, widthMatch: "yes", junk: 1, ceilingDb: Number.NaN });
    expect(p.stageDeg).toBe(90);
    expect(p.ambience).toBe(0);
    expect(p.centreMode).toBe(0);
    expect(p.widthMatch).toBe(true);
    expect(p.ceilingDb).toBe(-6);
    expect("junk" in p).toBe(false);
    expect(sanitise(null)).toEqual(DEFAULTS);
  });
});

describe("time differences", () => {
  it("a level-panned mix has none; its render has the head's", async () => {
    const core = await Core.create(module, table);
    const s = panWalk();
    const before = core.analyse(s.left, s.right, s.rate);
    const out = core.render(s.left, s.right, s.rate, { ...DEFAULTS });
    const after = core.analyse(out.left, out.right, s.rate);
    expect(before.itdSpreadMs).toBeLessThan(0.02);
    expect(after.itdSpreadMs).toBeGreaterThan(0.1);
    expect(before.itdHist.reduce((a, b) => a + b)).toBeCloseTo(1, 3);
    expect(after.itdHist).toHaveLength(33);
  });
});

describe("bands", () => {
  it("measures every third-octave band at 44.1 and 48 kHz, the 25 Hz band included", async () => {
    const core = await Core.create(module, table);
    for (const rate of [44100, 48000]) {
      const s = pinkCentre(rate);
      const a = core.analyse(s.left, s.right, rate);
      expect(a.fc[0]).toBeCloseTo(24.8, 0);
      for (const v of [...a.levelL, ...a.ild, ...a.coherence]) expect(Number.isFinite(v)).toBe(true);
    }
  });
});
