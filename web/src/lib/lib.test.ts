import { describe, expect, it } from "vitest";
import { toStereo } from "./audio";
import { clampLoop, positionAt } from "./engine";
import { formatPrecise, formatTime } from "./format";
import { computePeaks, normalisePeaks } from "./peaks";
import { demoGroove, panWalk, SIGNALS } from "./signals";
import { decodeWav, encodeWav, isWav, WavError } from "./wav";

/** Build a WAV by hand, independently of encodeWav, to test the reader. */
function wav(opts: { format: number; bits: number; channels: number; rate: number; frames: number; sample: (i: number, c: number) => number; extensible?: boolean; extraChunk?: boolean }): ArrayBuffer {
  const bytes = opts.bits / 8;
  const data = opts.frames * opts.channels * bytes;
  const fmtLen = opts.extensible ? 40 : 16;
  const extra = opts.extraChunk ? 8 + 5 + 1 : 0; // an odd-length chunk, padded
  const buf = new ArrayBuffer(12 + 8 + fmtLen + extra + 8 + data);
  const v = new DataView(buf);
  const s = (o: number, t: string) => [...t].forEach((ch, i) => v.setUint8(o + i, ch.charCodeAt(0)));
  s(0, "RIFF"); v.setUint32(4, buf.byteLength - 8, true); s(8, "WAVE");
  s(12, "fmt "); v.setUint32(16, fmtLen, true);
  v.setUint16(20, opts.extensible ? 0xfffe : opts.format, true);
  v.setUint16(22, opts.channels, true); v.setUint32(24, opts.rate, true);
  v.setUint32(28, opts.rate * opts.channels * bytes, true); v.setUint16(32, opts.channels * bytes, true);
  v.setUint16(34, opts.bits, true);
  if (opts.extensible) { v.setUint16(36, 22, true); v.setUint16(44, opts.format, true); }
  let o = 20 + fmtLen;
  if (opts.extraChunk) { s(o, "LIST"); v.setUint32(o + 4, 5, true); o += 8 + 6; }
  s(o, "data"); v.setUint32(o + 4, data, true); o += 8;
  for (let i = 0; i < opts.frames; i++) for (let c = 0; c < opts.channels; c++) {
    const x = opts.sample(i, c);
    if (opts.format === 3) v.setFloat32(o, x, true);
    else if (opts.bits === 16) v.setInt16(o, Math.round(x * 32767), true);
    else if (opts.bits === 24) { const q = Math.round(x * 8388607); v.setUint8(o, q & 255); v.setUint8(o + 1, (q >> 8) & 255); v.setUint8(o + 2, (q >> 16) & 255); }
    else if (opts.bits === 8) v.setUint8(o, Math.round(x * 127) + 128);
    else v.setInt32(o, Math.round(x * 2147483647), true);
    o += bytes;
  }
  return buf;
}

describe("WAV", () => {
  const sine = (i: number, c: number) => 0.5 * Math.sin(i / 7 + c);
  for (const [format, bits] of [[1, 8], [1, 16], [1, 24], [1, 32], [3, 32]] as const) {
    it(`reads ${format === 3 ? "float" : "PCM"} ${bits}-bit and keeps the file's rate`, () => {
      const pcm = decodeWav(wav({ format, bits, channels: 2, rate: 44100, frames: 500, sample: sine }));
      expect(pcm.rate).toBe(44100);
      expect(pcm.channels).toHaveLength(2);
      const tol = bits === 8 ? 0.02 : 1e-4;
      for (let i = 0; i < 500; i += 37) expect(Math.abs(pcm.channels[1][i] - sine(i, 1))).toBeLessThan(tol);
    });
  }
  it("reads WAVE_FORMAT_EXTENSIBLE, skips unknown chunks with odd lengths, and a file cut short", () => {
    const full = wav({ format: 1, bits: 24, channels: 6, rate: 48000, frames: 100, sample: sine, extensible: true, extraChunk: true });
    const pcm = decodeWav(full);
    expect(pcm.channels).toHaveLength(6);
    expect(pcm.channels[0].length).toBe(100);
    expect(decodeWav(full.slice(0, full.byteLength - 18 * 10)).channels[0].length).toBe(90);
  });
  it("refuses what it cannot read, in plain words", () => {
    expect(isWav(new ArrayBuffer(4))).toBe(false);
    expect(() => decodeWav(new ArrayBuffer(64))).toThrow(WavError);
    expect(() => decodeWav(wav({ format: 2, bits: 16, channels: 2, rate: 48000, frames: 4, sample: sine }))).toThrow(/compressed/);
    expect(() => decodeWav(wav({ format: 1, bits: 16, channels: 2, rate: 4000, frames: 4, sample: sine }))).toThrow(/sample rate/);
  });
  it("round-trips 24-bit within dither and 32-bit float exactly", async () => {
    const l = new Float32Array(1000).map((_, i) => 0.8 * Math.sin(i / 5));
    const r = new Float32Array(1000).map((_, i) => -0.3 * Math.cos(i / 9));
    const p24 = decodeWav(await encodeWav(l, r, 96000).arrayBuffer());
    expect(p24.rate).toBe(96000);
    expect(p24.bits).toBe(24);
    for (let i = 0; i < 1000; i++) expect(Math.abs(p24.channels[0][i] - l[i])).toBeLessThan(3 / 8388607);
    const f32 = decodeWav(await encodeWav(l, r, 48000, "float32").arrayBuffer());
    expect(Array.from(f32.channels[1])).toEqual(Array.from(r));
  });
  it("clips 24-bit at full scale instead of wrapping round", async () => {
    const hot = new Float32Array([1.5, -1.5, 1, -1]);
    const p = decodeWav(await encodeWav(hot, hot, 48000).arrayBuffer());
    expect(p.channels[0][0]).toBeGreaterThan(0.999);
    expect(p.channels[0][1]).toBeLessThan(-0.999);
  });
});

describe("stereo from any layout", () => {
  it("copies mono to both sides and says so", () => {
    const m = new Float32Array([0.1, 0.2]);
    const s = toStereo([m]);
    expect(Array.from(s.right)).toEqual(Array.from(m));
    expect(s.note).toMatch(/Mono/);
  });
  it("folds 5.1 down without the LFE and without overload", () => {
    const one = new Float32Array([1]);
    const zero = new Float32Array([0]);
    const s = toStereo([one, one, one, one, one, one]);
    expect(s.left[0]).toBeCloseTo(1, 5);
    expect(toStereo([zero, zero, zero, one, zero, zero]).left[0]).toBe(0);
  });
  it("folds any other count down with equal weight per side", () => {
    const c = [1, 2, 3, 4].map((v) => new Float32Array([v]));
    const s = toStereo(c);
    expect(s.left[0]).toBeCloseTo((1 + 3) / 2);
    expect(s.right[0]).toBeCloseTo((2 + 4) / 2);
  });
  it("refuses no channels", () => {
    expect(() => toStereo([])).toThrow();
  });
});

describe("test signals", () => {
  it("are the same every time", () => {
    expect(Array.from(demoGroove().left.slice(5000, 5100))).toEqual(Array.from(demoGroove().left.slice(5000, 5100)));
  });
  it("stay under full scale and have cues in order", () => {
    for (const s of SIGNALS.map((x) => x.make())) {
      let peak = 0;
      for (let i = 0; i < s.left.length; i++) peak = Math.max(peak, Math.abs(s.left[i]), Math.abs(s.right[i]));
      expect(peak).toBeLessThan(1);
      expect(peak).toBeGreaterThan(0.1);
      expect(s.cues.map((c) => c.at)).toEqual([...s.cues.map((c) => c.at)].sort((a, b) => a - b));
    }
  });
  it("pan walk's first burst is in the left channel only", () => {
    const s = panWalk();
    const end = Math.round(s.cues[1].at * s.rate) - 100;
    let r = 0, l = 0;
    for (let i = 0; i < end; i++) { l += s.left[i] ** 2; r += s.right[i] ** 2; }
    expect(r / l).toBeLessThan(1e-6);
  });
});

describe("player maths and formatting", () => {
  it("wraps the position inside a loop", () => {
    expect(positionAt(1, 2, 10, null)).toBe(3);
    expect(positionAt(1, 20, 10, null)).toBe(10);
    expect(positionAt(2, 5, 10, { start: 2, end: 4 })).toBeCloseTo(3);
    expect(clampLoop(5, 1, 10)).toEqual({ start: 1, end: 5 });
    expect(clampLoop(1, 1.1, 10)).toBeNull();
  });
  it("formats times", () => {
    expect(formatTime(65)).toBe("1:05");
    expect(formatTime(Number.NaN)).toBe("0:00");
    expect(formatPrecise(61.25)).toBe("1:01.3");
  });
  it("draws peaks from the loudest sample per slice", () => {
    const p = computePeaks([new Float32Array([0, 0.5, -1, 0.25])], 2);
    expect(Array.from(p)).toEqual([0.5, 1]);
    expect(Array.from(normalisePeaks(new Float32Array([0, 0])))).toEqual([0, 0]);
  });
});

describe("input checks", () => {
  it("tells a float over from a clipped master", async () => {
    const { inspect } = await import("./audio");
    const over = new Float32Array([0, 2, -0.5]);
    expect(inspect(over, over)[0]).toMatch(/6\.0 dB above full scale/);
    const pinned = new Float32Array(100).fill(1);
    expect(inspect(pinned, pinned)[0]).toMatch(/200 samples at full scale/);
    expect(inspect(new Float32Array(4), new Float32Array(4))).toEqual(["The file is silent."]);
  });
  it("refuses a WAV with a header and no audio", () => {
    const empty = encodeWav(new Float32Array(0), new Float32Array(0), 48000);
    return empty.arrayBuffer().then((b) => expect(() => decodeWav(b)).toThrow(/no audio/));
  });
});
