// WAV reading and writing. Reading WAV here, rather than through the browser's decoder, keeps the
// file's own sample rate and bit depth: the browser decodes everything to the rate of its audio
// output (often 48 kHz), which would hide a 44.1 kHz master behind a resampler. Other formats
// still go through the browser.

export interface Pcm {
  rate: number;
  channels: Float32Array[];
  /** Bits per sample in the file, and whether they were floating point. */
  bits: number;
  float: boolean;
}

export class WavError extends Error {}

const tag = (v: DataView, o: number) => String.fromCharCode(v.getUint8(o), v.getUint8(o + 1), v.getUint8(o + 2), v.getUint8(o + 3));

export function isWav(bytes: ArrayBuffer): boolean {
  if (bytes.byteLength < 12) return false;
  const v = new DataView(bytes);
  return (tag(v, 0) === "RIFF" || tag(v, 0) === "RF64") && tag(v, 8) === "WAVE";
}

/** Decode PCM (8, 16, 24 or 32-bit integer) and IEEE float (32 or 64-bit) WAV, any channel count. */
export function decodeWav(bytes: ArrayBuffer): Pcm {
  if (!isWav(bytes)) throw new WavError("This is not a WAV file.");
  const v = new DataView(bytes);
  let fmt: { format: number; channels: number; rate: number; bits: number; align: number } | null = null;
  let dataAt = -1;
  let dataLen = 0;
  let o = 12;
  // RF64 keeps the true data size in a ds64 chunk; the RIFF sizes read 0xFFFFFFFF.
  let ds64Data = -1;
  while (o + 8 <= v.byteLength) {
    const id = tag(v, o);
    const size = v.getUint32(o + 4, true);
    const body = o + 8;
    if (id === "ds64" && size >= 16) {
      ds64Data = v.getUint32(body + 8, true) + v.getUint32(body + 12, true) * 2 ** 32;
    } else if (id === "fmt ") {
      if (size < 16) throw new WavError("The WAV header is damaged.");
      let format = v.getUint16(body, true);
      const channels = v.getUint16(body + 2, true);
      const rate = v.getUint32(body + 4, true);
      const align = v.getUint16(body + 12, true);
      const bits = v.getUint16(body + 14, true);
      // WAVE_FORMAT_EXTENSIBLE: the real format is the first two bytes of the sub-format GUID.
      if (format === 0xfffe && size >= 40) format = v.getUint16(body + 24, true);
      fmt = { format, channels, rate, bits, align };
    } else if (id === "data") {
      dataAt = body;
      const declared = size === 0xffffffff && ds64Data >= 0 ? ds64Data : size;
      // A file cut short (a recorder that crashed, a partial download) keeps what is there.
      dataLen = Math.min(declared, v.byteLength - body);
      break;
    }
    // Chunks are padded to an even length.
    o = body + size + (size & 1);
  }
  if (!fmt) throw new WavError("The WAV file has no format chunk.");
  if (dataAt < 0) throw new WavError("The WAV file has no audio data.");
  const { format, channels, rate, bits, align } = fmt;
  if (channels < 1) throw new WavError("The WAV file says it has no channels.");
  if (rate < 8000 || rate > 384000) throw new WavError(`A sample rate of ${rate} Hz is outside what SoundStage takes (8 to 384 kHz).`);
  const isFloat = format === 3;
  if (format !== 1 && !isFloat) throw new WavError("This WAV is compressed (not PCM or float). Export it as PCM WAV, or as FLAC.");
  if (isFloat ? bits !== 32 && bits !== 64 : ![8, 16, 24, 32].includes(bits)) throw new WavError(`${bits}-bit WAV is not supported.`);
  const bytesPer = bits / 8;
  const frameBytes = Math.max(align, bytesPer * channels);
  const frames = Math.floor(dataLen / frameBytes);
  if (frames === 0) throw new WavError("The WAV file has a header but no audio in it.");
  const out = Array.from({ length: channels }, () => new Float32Array(frames));
  for (let c = 0; c < channels; c++) {
    const ch = out[c];
    let p = dataAt + c * bytesPer;
    for (let i = 0; i < frames; i++, p += frameBytes) {
      let s: number;
      if (isFloat) s = bits === 32 ? v.getFloat32(p, true) : v.getFloat64(p, true);
      else if (bits === 16) s = v.getInt16(p, true) / 32768;
      else if (bits === 24) s = ((v.getUint8(p) | (v.getUint8(p + 1) << 8) | (v.getInt8(p + 2) << 16)) / 8388608);
      else if (bits === 32) s = v.getInt32(p, true) / 2147483648;
      else s = (v.getUint8(p) - 128) / 128;
      ch[i] = Number.isFinite(s) ? s : 0;
    }
  }
  return { rate, channels: out, bits, float: isFloat };
}

/**
 * Stereo WAV: 24-bit PCM with TPDF dither (the usual delivery format), or 32-bit float, which
 * keeps everything the engine made, including anything above full scale.
 */
export function encodeWav(left: Float32Array, right: Float32Array, rate: number, format: "pcm24" | "float32" = "pcm24"): Blob {
  const n = Math.min(left.length, right.length);
  const bytesPer = format === "pcm24" ? 3 : 4;
  const dataLen = n * 2 * bytesPer;
  const buf = new ArrayBuffer(44 + dataLen + (dataLen & 1));
  const v = new DataView(buf);
  const str = (o: number, s: string) => {
    for (let i = 0; i < 4; i++) v.setUint8(o + i, s.charCodeAt(i));
  };
  str(0, "RIFF");
  v.setUint32(4, 36 + dataLen + (dataLen & 1), true);
  str(8, "WAVE");
  str(12, "fmt ");
  v.setUint32(16, 16, true);
  v.setUint16(20, format === "pcm24" ? 1 : 3, true);
  v.setUint16(22, 2, true);
  v.setUint32(24, rate, true);
  v.setUint32(28, rate * 2 * bytesPer, true);
  v.setUint16(32, 2 * bytesPer, true);
  v.setUint16(34, bytesPer * 8, true);
  str(36, "data");
  v.setUint32(40, dataLen, true);
  let o = 44;
  // A small fixed-seed generator: the same render always writes the same file.
  let seed = 0x9e3779b9;
  const rnd = () => {
    seed ^= seed << 13;
    seed ^= seed >>> 17;
    seed ^= seed << 5;
    return (seed >>> 0) / 4294967296;
  };
  for (let i = 0; i < n; i++) {
    for (const ch of [left, right]) {
      if (format === "float32") {
        v.setFloat32(o, ch[i], true);
        o += 4;
      } else {
        // TPDF dither of one LSB peak to peak before rounding, then clip to the 24-bit range.
        const s = Math.round(ch[i] * 8388607 + (rnd() - rnd()));
        const q = Math.max(-8388608, Math.min(8388607, s));
        v.setUint8(o, q & 0xff);
        v.setUint8(o + 1, (q >> 8) & 0xff);
        v.setUint8(o + 2, (q >> 16) & 0xff);
        o += 3;
      }
    }
  }
  return new Blob([buf], { type: "audio/wav" });
}
