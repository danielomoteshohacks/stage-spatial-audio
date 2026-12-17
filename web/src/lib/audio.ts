// Turning whatever the listener drops into the engine's input: two equal-length float channels
// at one sample rate, with a plain note of anything changed on the way.
import { decodeWav, isWav, WavError } from "./wav";

export interface Source {
  name: string;
  rate: number;
  left: Float32Array;
  right: Float32Array;
  /** Plain notes on what happened to the file on the way in (downmix, resampling, ...). */
  notes: string[];
  /** "file" for a file the listener chose, otherwise the test signal's id. */
  kind: string;
  /** Description of the format, for the file card. */
  format: string;
}

export const ACCEPT = [".wav", ".flac", ".mp3", ".ogg", ".oga", ".opus", ".m4a", ".aac", ".webm"];

/** Two channels from any number: mono is copied to both, more than two are folded down. */
export function toStereo(channels: Float32Array[]): { left: Float32Array; right: Float32Array; note: string | null } {
  if (channels.length === 0) throw new WavError("The file has no audio channels.");
  if (channels.length === 1) return { left: channels[0], right: channels[0].slice(), note: "Mono file: the same signal is in both channels, so it renders to the centre." };
  if (channels.length === 2) return { left: channels[0], right: channels[1], note: null };
  const n = channels[0].length;
  const left = new Float32Array(n), right = new Float32Array(n);
  const g = Math.SQRT1_2;
  if (channels.length === 6) {
    // 5.1 in the usual WAV order (L R C LFE Ls Rs), folded down as ITU-R BS.775 does, without the LFE.
    const [L, R, C, , Ls, Rs] = channels;
    for (let i = 0; i < n; i++) {
      left[i] = (L[i] + g * C[i] + g * Ls[i]) / (1 + 2 * g);
      right[i] = (R[i] + g * C[i] + g * Rs[i]) / (1 + 2 * g);
    }
  } else {
    // Any other layout: odd channels to the left, even to the right, equal weight.
    const k = channels.length;
    for (let c = 0; c < k; c++) {
      const dst = c % 2 === 0 ? left : right;
      const ch = channels[c];
      const w = 1 / Math.ceil((c % 2 === 0 ? k : k - 1) / 2);
      for (let i = 0; i < n; i++) dst[i] += w * ch[i];
    }
  }
  return { left, right, note: `${channels.length}-channel file folded down to stereo.` };
}

function extension(name: string): string {
  const i = name.lastIndexOf(".");
  return i < 0 ? "" : name.slice(i).toLowerCase();
}

/** Read a file the listener chose. `decode` is the browser's decoder, used for anything but WAV. */
export async function readFile(file: File, decode: (bytes: ArrayBuffer) => Promise<AudioBuffer>): Promise<Source> {
  const bytes = await file.arrayBuffer();
  if (bytes.byteLength === 0) throw new WavError(`${file.name} is empty.`);
  if (isWav(bytes)) {
    const pcm = decodeWav(bytes);
    const st = toStereo(pcm.channels);
    return {
      name: file.name,
      rate: pcm.rate,
      left: st.left,
      right: st.right,
      notes: st.note ? [st.note] : [],
      kind: "file",
      format: `WAV, ${pcm.float ? `${pcm.bits}-bit float` : `${pcm.bits}-bit`}, ${pcm.channels.length} ch`,
    };
  }
  let buffer: AudioBuffer;
  try {
    buffer = await decode(bytes);
  } catch {
    const ext = extension(file.name);
    throw new WavError(
      ACCEPT.includes(ext)
        ? `This browser could not decode ${file.name}. It may be damaged, or in a variant this browser does not read; a WAV or FLAC copy will work.`
        : `${file.name} does not look like an audio file SoundStage can read (WAV, FLAC, MP3, Ogg, Opus, M4A/AAC).`,
    );
  }
  const channels = Array.from({ length: buffer.numberOfChannels }, (_, c) => buffer.getChannelData(c));
  const st = toStereo(channels);
  const notes = st.note ? [st.note] : [];
  notes.push(`Decoded by the browser at ${(buffer.sampleRate / 1000).toFixed(1)} kHz, which may not be the file's own rate.`);
  return {
    name: file.name,
    rate: buffer.sampleRate,
    left: st.left,
    right: st.right,
    notes,
    kind: "file",
    format: `${extension(file.name).slice(1).toUpperCase() || "Audio"}, ${buffer.numberOfChannels} ch`,
  };
}

/** Facts worth a warning before rendering: silence, clipping already in the file, float overs. */
export function inspect(left: Float32Array, right: Float32Array): string[] {
  let peak = 0, atFull = 0;
  for (let i = 0; i < left.length; i++) {
    const a = Math.abs(left[i]), b = Math.abs(right[i]);
    if (a > peak) peak = a;
    if (b > peak) peak = b;
    // Samples pinned at full scale (but not above it) are the mark of a clipped master.
    if (a >= 0.9999 && a <= 1.0001) atFull++;
    if (b >= 0.9999 && b <= 1.0001) atFull++;
  }
  const out: string[] = [];
  if (peak === 0) out.push("The file is silent.");
  else if (peak > 1.0001)
    // Only float files can hold this. Nothing is lost: the render is limited to the ceiling.
    out.push(`The file peaks ${(20 * Math.log10(peak)).toFixed(1)} dB above full scale (a float file can). The render is brought under the ceiling; a fixed-point export of the original would clip.`);
  else if (atFull > 64) out.push(`The file already has ${atFull.toLocaleString("en")} samples at full scale, so it was probably clipped before it reached SoundStage.`);
  return out;
}
