// Runs the built WebAssembly core under Node: checks that it loads with no imports, renders a
// left-panned source to the left at the same loudness, and times a four-minute render.
// Usage: node core/tests/wasm_check.mjs [seconds]
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";

const root = fileURLToPath(new URL("../../", import.meta.url));
const bytes = readFileSync(root + "web/src/lib/core/soundstage.wasm");
const table = readFileSync(root + "web/src/lib/core/ku100-horizontal.bin");
const { instance } = await WebAssembly.instantiate(bytes, {});
const x = instance.exports;
const mem = () => x.memory.buffer;

let failures = 0;
const check = (ok, msg) => { console.log(`${ok ? "ok  " : "FAIL"} ${msg}`); if (!ok) failures++; };

const tp = x.ss_alloc(table.length);
new Uint8Array(mem(), tp, table.length).set(table);
check(x.ss_hrtf_load(tp, table.length) === 1, "head filter table loads");

const rate = 48000;
const seconds = Number(process.argv[2] ?? 240);
const n = rate * seconds;
const base = x.ss_mark();
const il = x.ss_alloc(4 * n), ir = x.ss_alloc(4 * n), ol = x.ss_alloc(4 * n), or = x.ss_alloc(4 * n);
// Deterministic noise: a source in the left channel plus a quieter independent right channel.
let s = 12345;
const rnd = () => ((s = (s * 1103515245 + 12345) >>> 0) / 4294967296) * 2 - 1;
{
  const L = new Float32Array(mem(), il, n), R = new Float32Array(mem(), ir, n);
  let pl = 0, pr = 0;
  for (let i = 0; i < n; i++) { pl = 0.97 * pl + 0.1 * rnd(); pr = 0.97 * pr + 0.1 * rnd(); L[i] = pl; R[i] = 0.1 * pr; }
}
const params = new Float32Array([120, 30, 0, 0.5, 110, 1, 1, 1, -1, 0]);
const pp = x.ss_alloc(4 * params.length);
new Float32Array(mem(), pp, params.length).set(params);
const t0 = performance.now();
const h = x.ss_render_create(il, ir, ol, or, n, rate, pp, params.length);
check(h !== 0, "renderer created");
let steps = 0;
while (x.ss_render_step(h, 256) < 1) steps++;
const t1 = performance.now();
const rep = new Float32Array(mem(), x.ss_render_report(h), 12);
console.log(`render ${seconds} s of 48 kHz stereo: ${((t1 - t0) / 1000).toFixed(2)} s, ` +
  `${(seconds / ((t1 - t0) / 1000)).toFixed(0)}x real time, ${steps} progress steps`);
console.log(`report: in ${rep[1].toFixed(2)} LUFS, out ${rep[2].toFixed(2)} LUFS, gain ${rep[3].toFixed(2)} dB, ` +
  `limiter ${rep[4].toFixed(2)} dB, true peak ${rep[5].toFixed(2)} dBTP`);
check(Math.abs(rep[1] - rep[2]) < 0.5, "loudness kept");
check(rep[5] <= -0.95, "under the true-peak ceiling");
const t2 = performance.now();
const ap = x.ss_analyse(ol, or, n, rate);
const t3 = performance.now();
const a = new Float32Array(mem(), ap, x.ss_analysis_size());
console.log(`analysis: ${((t3 - t2) / 1000).toFixed(2)} s; IACC ${a[15].toFixed(3)} at ${a[16].toFixed(3)} ms`);
check(a[16] > 0.1, "a left source arrives at the right ear later");
const L = new Float32Array(mem(), ol, n);
check(L.every(Number.isFinite), "no NaN or infinity in the output");
x.ss_release(base);
console.log(`memory: ${(mem().byteLength / 1048576).toFixed(0)} MB`);
process.exit(failures ? 1 : 0);
