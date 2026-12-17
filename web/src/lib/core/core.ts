// The TypeScript side of the C++ core (core/src/api.cpp). Runs anywhere WebAssembly does: in the
// render worker in the browser, and under Node in the unit tests, which render real audio through
// the same module the site ships.
//
// Memory: WebAssembly memory can grow but never shrink, so a long song would keep its peak
// footprint for the life of the page. Each job therefore gets a fresh instance of the (compiled
// once) module, and the instance is dropped when the job ends, which hands the memory back.

import { parseAnalysis, type Analysis } from "./analysis";
import { paramArray, type Params } from "./params";

interface Exports {
  memory: WebAssembly.Memory;
  ss_version(): number;
  ss_alloc(bytes: number): number;
  ss_mark(): number;
  ss_release(mark: number): void;
  ss_hrtf_load(ptr: number, size: number): number;
  ss_render_create(il: number, ir: number, ol: number, or: number, n: number, rate: number, params: number, count: number): number;
  ss_render_step(handle: number, budget: number): number;
  ss_render_report(handle: number): number;
  ss_analyse(l: number, r: number, n: number, rate: number): number;
  ss_analysis_size(): number;
  ss_ear_response(az: number, rate: number, out: number): number;
}

/** What the render reports about itself (RenderReport in core/src/render.hpp). */
export interface RenderReport {
  engine: number;
  lufsIn: number;
  lufsOut: number;
  gainDb: number;
  limiterDb: number;
  truePeakDb: number;
  maxSideLiftDb: number;
  meanSideLiftDb: number;
  maxEqDb: number;
  minEqDb: number;
  seconds: number;
}

export class CoreError extends Error {}

/** Largest input the engine accepts, in samples per channel: 15 minutes at 48 kHz. Four
 * song-length float buffers plus the engine's working set come to about 600 MB at this size,
 * which is near what a phone browser will give one tab. */
export const MAX_FRAMES = 48_000 * 60 * 15;

// Pointers come back from WebAssembly as signed 32-bit numbers; past 2 GB they read negative.
const ptr = (p: number) => p >>> 0;

const HOP = 512;

export class Core {
  private constructor(private x: Exports) {}

  /** A fresh instance with the head filter table loaded. */
  static async create(module: WebAssembly.Module, table: Uint8Array): Promise<Core> {
    const instance = await WebAssembly.instantiate(module, {});
    const core = new Core(instance.exports as unknown as Exports);
    const p = core.alloc(table.byteLength);
    new Uint8Array(core.x.memory.buffer, p, table.byteLength).set(table);
    if (core.x.ss_hrtf_load(p, table.byteLength) !== 1) throw new CoreError("The head filter table is damaged.");
    return core;
  }

  get version(): number {
    return this.x.ss_version();
  }

  private alloc(bytes: number): number {
    const p = ptr(this.x.ss_alloc(bytes));
    if (p === 0) throw new CoreError("This browser did not give the engine enough memory for a file this long.");
    return p;
  }

  private put(data: Float32Array): number {
    const p = this.alloc(data.byteLength);
    new Float32Array(this.x.memory.buffer, p, data.length).set(data);
    return p;
  }

  private floats(p: number, n: number): Float32Array {
    return new Float32Array(this.x.memory.buffer, p, n);
  }

  /**
   * Render a stereo signal. `onProgress` gets 0..1 between slices (both passes); return false
   * from it to stop early, which throws.
   */
  render(
    left: Float32Array,
    right: Float32Array,
    rate: number,
    params: Params,
    onProgress?: (fraction: number) => boolean | void,
  ): { left: Float32Array; right: Float32Array; report: RenderReport } {
    const n = left.length;
    if (n !== right.length) throw new CoreError("The two channels have different lengths.");
    if (n === 0) throw new CoreError("The file has no audio in it.");
    if (n > MAX_FRAMES) throw new CoreError("The file is longer than the engine takes in one go (15 minutes at 48 kHz).");
    const t0 = performance.now();
    const mark = this.x.ss_mark();
    try {
      const il = this.put(left);
      const ir = this.put(right);
      const ol = this.alloc(4 * n);
      const or = this.alloc(4 * n);
      const pa = paramArray(params);
      const pp = this.put(pa);
      const h = ptr(this.x.ss_render_create(il, ir, ol, or, n, rate, pp, pa.length));
      if (h === 0) throw new CoreError("The engine could not start this render (sample rate out of range or out of memory).");
      // About 0.3 s of 48 kHz audio per slice: fine progress, negligible call overhead.
      const budget = Math.max(8, Math.round(rate / HOP / 3));
      let done = 0;
      while (done < 1) {
        done = this.x.ss_render_step(h, budget);
        if (onProgress && onProgress(Math.min(1, done)) === false) throw new CoreError("Stopped.");
      }
      const r = this.floats(ptr(this.x.ss_render_report(h)), 11);
      if (r[10] !== 0) throw new CoreError("This browser did not give the engine enough memory for a file this long.");
      const report: RenderReport = {
        engine: this.version,
        lufsIn: r[1],
        lufsOut: r[2],
        gainDb: r[3],
        limiterDb: r[4],
        truePeakDb: r[5],
        maxSideLiftDb: r[6],
        meanSideLiftDb: r[7],
        maxEqDb: r[8],
        minEqDb: r[9],
        seconds: (performance.now() - t0) / 1000,
      };
      // slice() copies out of linear memory, which is about to be reused.
      return { left: this.floats(ol, n).slice(), right: this.floats(or, n).slice(), report };
    } finally {
      this.x.ss_release(mark);
    }
  }

  analyse(left: Float32Array, right: Float32Array, rate: number): Analysis {
    if (left.length === 0) throw new CoreError("The file has no audio in it.");
    const mark = this.x.ss_mark();
    try {
      const l = this.put(left);
      const r = this.put(right);
      const a = ptr(this.x.ss_analyse(l, r, left.length, rate));
      if (a === 0) throw new CoreError("The analysis could not run on this file.");
      return parseAnalysis(this.floats(a, this.x.ss_analysis_size()).slice());
    } finally {
      this.x.ss_release(mark);
    }
  }

  /** Magnitude (dB) of both ears' filters at `az` degrees (positive left), on 1025 bins up to rate/2. */
  earResponse(az: number, rate: number): { left: Float32Array; right: Float32Array } {
    const mark = this.x.ss_mark();
    try {
      const out = this.alloc(4 * 2050);
      if (this.x.ss_ear_response(az, rate, out) !== 1) throw new CoreError("The head filter table is not loaded.");
      const f = this.floats(out, 2050);
      return { left: f.slice(0, 1025), right: f.slice(1025) };
    } finally {
      this.x.ss_release(mark);
    }
  }
}
