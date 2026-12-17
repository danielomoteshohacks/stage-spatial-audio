// End-to-end run of the built page in real Chromium: what a visitor does, on a desktop and on a
// phone profile, plus the awkward cases. Run after `npm run build`:
//   node e2e/workbench.mjs [--out dir]
// Needs the `playwright` package, and either its Chromium or CHROME_PATH set to a Chrome. Writes results.json and screenshots to --out
// (default e2e-out) and exits non-zero if any check fails. Inputs are generated here: no fixtures.
import { spawn, spawnSync } from "node:child_process";
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { createRequire } from "node:module";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const require = createRequire(import.meta.url);
const { chromium } = require("playwright");
const here = dirname(fileURLToPath(import.meta.url));
const outArg = process.argv.indexOf("--out");
const OUT = outArg > 0 ? process.argv[outArg + 1] : join(here, "..", "e2e-out");
mkdirSync(OUT, { recursive: true });
const PORT = 4319;
const base = `http://127.0.0.1:${PORT}`;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const results = [];
let failed = 0;
function check(name, ok, detail = {}) {
  results.push({ name, ok: !!ok, ...detail });
  if (!ok) failed++;
  console.log(`${ok ? "ok  " : "FAIL"} ${name}${Object.keys(detail).length ? " " + JSON.stringify(detail) : ""}`);
}

// ---------- generated inputs ----------
function wavBytes({ rate, channels, bits, float = false, frames, sample, extensible = false }) {
  const bytes = bits / 8;
  const data = frames * channels * bytes;
  const fmtLen = extensible ? 40 : 16;
  const buf = Buffer.alloc(12 + 8 + fmtLen + 8 + data);
  buf.write("RIFF", 0);
  buf.writeUInt32LE(buf.length - 8, 4);
  buf.write("WAVE", 8);
  buf.write("fmt ", 12);
  buf.writeUInt32LE(fmtLen, 16);
  buf.writeUInt16LE(extensible ? 0xfffe : float ? 3 : 1, 20);
  buf.writeUInt16LE(channels, 22);
  buf.writeUInt32LE(rate, 24);
  buf.writeUInt32LE(rate * channels * bytes, 28);
  buf.writeUInt16LE(channels * bytes, 32);
  buf.writeUInt16LE(bits, 34);
  if (extensible) {
    buf.writeUInt16LE(22, 36);
    buf.writeUInt16LE(bits, 38);
    buf.writeUInt32LE(0, 40);
    buf.writeUInt16LE(float ? 3 : 1, 44);
  }
  let o = 20 + fmtLen;
  buf.write("data", o);
  buf.writeUInt32LE(data, o + 4);
  o += 8;
  for (let i = 0; i < frames; i++)
    for (let c = 0; c < channels; c++) {
      const x = sample(i, c);
      if (float) buf.writeFloatLE(x, o);
      else if (bits === 8) buf.writeUInt8(Math.max(0, Math.min(255, Math.round(x * 127) + 128)), o);
      else if (bits === 16) buf.writeInt16LE(Math.max(-32768, Math.min(32767, Math.round(x * 32767))), o);
      else if (bits === 24) buf.writeIntLE(Math.max(-8388608, Math.min(8388607, Math.round(x * 8388607))), o, 3);
      else buf.writeInt32LE(Math.max(-2147483648, Math.min(2147483647, Math.round(x * 2147483647))), o);
      o += bytes;
    }
  return buf;
}
let seed = 1;
const rnd = () => ((seed = (seed * 1103515245 + 12345) >>> 0) / 4294967296) * 2 - 1;
// A small mix: a centred tone, a left-leaning and a right-leaning tone, and noise per side.
const mix = (rate) => (i, c) => {
  const t = i / rate;
  return (
    0.25 * Math.sin(2 * Math.PI * 220 * t) +
    (c === 0 ? 0.2 : 0.05) * Math.sin(2 * Math.PI * 660 * t) +
    (c === 1 ? 0.2 : 0.05) * Math.sin(2 * Math.PI * 990 * t) +
    0.05 * rnd()
  );
};

const inputs = [
  { file: "cd-44k1-16bit.wav", buf: () => wavBytes({ rate: 44100, channels: 2, bits: 16, frames: 44100 * 30, sample: mix(44100) }) },
  { file: "hires-96k-24bit.wav", buf: () => wavBytes({ rate: 96000, channels: 2, bits: 24, frames: 96000 * 20, sample: mix(96000) }) },
  { file: "mono-22k-8bit.wav", buf: () => wavBytes({ rate: 22050, channels: 1, bits: 8, frames: 22050 * 10, sample: mix(22050) }), note: /mono/i },
  { file: "surround-5.1-48k-24bit.wav", buf: () => wavBytes({ rate: 48000, channels: 6, bits: 24, extensible: true, frames: 48000 * 10, sample: (i, c) => 0.3 * Math.sin((i * (c + 1)) / 40) }), note: /5\.1|six|6/i },
  { file: "hot-float-48k.wav", buf: () => wavBytes({ rate: 48000, channels: 2, bits: 32, float: true, frames: 48000 * 10, sample: (i, c) => 1.6 * Math.sin(i / (20 + c)) }), note: /above full scale/i },
  { file: "silence.wav", buf: () => wavBytes({ rate: 48000, channels: 2, bits: 16, frames: 48000 * 5, sample: () => 0 }), note: /silen/i },
  { file: "one-sample.wav", buf: () => wavBytes({ rate: 48000, channels: 2, bits: 16, frames: 1, sample: () => 0.5 }) },
  { file: "empty-data.wav", buf: () => wavBytes({ rate: 48000, channels: 2, bits: 16, frames: 0, sample: () => 0 }), error: true },
  { file: "corrupt.wav", buf: () => Buffer.concat([Buffer.from("RIFF\0\0\0\0WAVEjunk"), Buffer.alloc(200, 7)]), error: true },
  { file: "not-audio.mp3", buf: () => Buffer.from("this is a text file, not audio\n".repeat(200)), error: true },
];
// Compressed formats go through the browser's own decoder; made with ffmpeg when it is installed.
if (spawnSync("ffmpeg", ["-version"]).status === 0) {
  const src = join(OUT, "_src.wav");
  writeFileSync(src, wavBytes({ rate: 44100, channels: 2, bits: 16, frames: 44100 * 15, sample: mix(44100) }));
  for (const [ext, args] of [["mp3", ["-b:a", "192k"]], ["flac", []], ["ogg", ["-c:a", "libvorbis"]], ["m4a", ["-c:a", "aac"]], ["opus", ["-c:a", "libopus"]]]) {
    const f = join(OUT, `_coded.${ext}`);
    if (spawnSync("ffmpeg", ["-y", "-loglevel", "error", "-i", src, ...args, f]).status === 0) {
      const bytes = readFileSync(f);
      inputs.push({ file: `coded.${ext}`, buf: () => bytes });
    }
    rmSync(f, { force: true });
  }
  rmSync(src, { force: true });
}

// ---------- server and browser ----------
const preview = spawn("npx", ["vite", "preview", "--host", "127.0.0.1", "--port", String(PORT), "--strictPort"], { cwd: join(here, ".."), stdio: "ignore" });
for (let i = 0; i < 60; i++) {
  try {
    if ((await fetch(base)).ok) break;
  } catch {
    await sleep(500);
  }
}

// CHROME_PATH runs an installed Chrome (as Lighthouse does in CI); otherwise Playwright's Chromium.
const browser = await chromium.launch({
  executablePath: process.env.CHROME_PATH || undefined,
  args: ["--autoplay-policy=no-user-gesture-required"],
});
const PHONE = { width: 412, height: 915 };
const DESKTOP = { width: 1440, height: 900 };

async function open(size, theme = "light") {
  const ctx = await browser.newContext({
    viewport: size,
    deviceScaleFactor: size.width < 600 ? 2 : 1,
    isMobile: size.width < 600,
    hasTouch: size.width < 600,
    colorScheme: theme,
    acceptDownloads: true,
  });
  const page = await ctx.newPage();
  const errors = [];
  page.on("pageerror", (e) => errors.push(`pageerror: ${e.message}`));
  page.on("console", (m) => {
    // Chrome warns when an AudioContext is made before a gesture; expected and harmless.
    if (m.type() === "error" && !/AudioContext/.test(m.text())) errors.push(`console: ${m.text()}`);
  });
  return { ctx, page, errors };
}

/** Wait until the current job is over: rendered (spatial selectable, no progress) or failed. */
async function settle(page, timeout = 120_000) {
  await page.waitForFunction(
    () => {
      const s = document.querySelector(".status");
      if (s?.classList.contains("err")) return true;
      const t = s?.textContent ?? "";
      const spatial = document.querySelector('[role="radio"].spatial');
      return spatial && !spatial.disabled && !/Rendering|Measuring|Reading|Generating/.test(t);
    },
    null,
    { timeout, polling: 100 },
  );
  const status = (await page.textContent(".status"))?.trim() ?? "";
  const error = await page.$eval(".status", (s) => s.classList.contains("err"));
  return { status, error };
}

async function heapMb(page) {
  const cdp = await page.context().newCDPSession(page);
  await cdp.send("Performance.enable");
  const { metrics } = await cdp.send("Performance.getMetrics");
  const m = Object.fromEntries(metrics.map((x) => [x.name, x.value]));
  return Math.round((m.JSHeapUsedSize ?? 0) / 1e6);
}

// Playwright passes a buffer over its protocol only up to 50 MB; bigger inputs (the long files)
// go through a temporary file with the same name, deleted straight after.
const TMP = mkdtempSync(join(tmpdir(), "soundstage-e2e-"));
async function upload(page, name, buffer) {
  if (buffer.length < 40e6) {
    await page.setInputFiles('input[type="file"]', { name, mimeType: name.endsWith(".wav") ? "audio/wav" : "application/octet-stream", buffer });
    return;
  }
  const path = join(TMP, name);
  writeFileSync(path, buffer);
  try {
    await page.setInputFiles('input[type="file"]', path);
  } finally {
    rmSync(path, { force: true });
  }
}

/** Wait for the page to show it took a new file (its name, or an error), then for the job. */
async function uploadAndSettle(page, name, buffer, timeout) {
  await upload(page, name, buffer);
  await page
    .waitForFunction((n) => document.body.textContent.includes(n) || !!document.querySelector(".status.err"), name, { timeout: 60_000 })
    .catch(() => {});
  return settle(page, timeout);
}

try {
  // 1. First visit on each profile: the demo renders on its own, measurements appear, no errors.
  for (const [label, size, theme] of [["desktop", DESKTOP, "light"], ["phone", PHONE, "dark"], ["desktop", DESKTOP, "dark"], ["phone", PHONE, "light"]]) {
    const { ctx, page, errors } = await open(size, theme);
    const t0 = Date.now();
    // Light is the default even on a dark system, so the dark runs ask for it in the address.
    await page.goto(theme === "dark" ? `${base}?theme=dark` : base);
    const r = await settle(page);
    const ms = Date.now() - t0;
    await sleep(300);
    const cells = await page.$$eval('[role="cell"]', (tds) => tds.length);
    const overflow = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
    await page.screenshot({ path: join(OUT, `first-visit-${label}-${theme}.png`), fullPage: true });
    check(`${label} ${theme}: demo renders on first visit`, !r.error && /spatial/i.test(r.status), { ms, status: r.status });
    check(`${label} ${theme}: measurements table filled`, cells > 10, { cells });
    check(`${label} ${theme}: nothing wider than the screen`, overflow <= 1, { overflow });
    check(`${label} ${theme}: no errors in the console`, errors.length === 0, { errors });
    await ctx.close();
  }

  // 2. Every kind of input, on the desktop profile, one after another in one page.
  {
    const { ctx, page, errors } = await open(DESKTOP);
    await page.goto(base);
    await settle(page);
    for (const inp of inputs) {
      const t0 = Date.now();
      const r = await uploadAndSettle(page, inp.file, inp.buf());
      const notes = await page.$$eval(".note", (ns) => ns.map((n) => n.textContent.trim()));
      const ms = Date.now() - t0;
      if (inp.error) check(`input ${inp.file}: refused with a message`, r.error && r.status.length > 10, { status: r.status, ms });
      else {
        check(`input ${inp.file}: renders`, !r.error, { status: r.status, ms });
        if (inp.note) check(`input ${inp.file}: says what it changed`, notes.some((n) => inp.note.test(n)), { notes });
      }
    }
    await page.screenshot({ path: join(OUT, "after-inputs.png"), fullPage: true });
    check("inputs: no errors in the console", errors.length === 0, { errors });
    // And the page recovers from a refused file: a good one after a bad one renders.
    await uploadAndSettle(page, "corrupt-again.wav", Buffer.from("RIFF0000WAVE"));
    const r = await uploadAndSettle(page, "recover.wav", wavBytes({ rate: 48000, channels: 2, bits: 16, frames: 48000 * 4, sample: mix(48000) }));
    check("inputs: a good file after a refused one renders", !r.error, { status: r.status });
    await ctx.close();
  }

  // 3. Export: the WAVs keep the source's rate and length; the report parses and agrees.
  {
    const { ctx, page } = await open(DESKTOP);
    await page.goto(base);
    await settle(page);
    const frames = 44100 * 12;
    await uploadAndSettle(page, "export-test.wav", wavBytes({ rate: 44100, channels: 2, bits: 16, frames, sample: mix(44100) }));
    for (const [label, bits, code] of [["WAV, 24-bit", 24, 1], ["32-bit float", 32, 3]]) {
      const [dl] = await Promise.all([page.waitForEvent("download"), page.getByRole("button", { name: label }).click()]);
      const b = readFileSync(await dl.path());
      const rate = b.readUInt32LE(24), ch = b.readUInt16LE(22), bps = b.readUInt16LE(34), fmt = b.readUInt16LE(20);
      const at = b.indexOf("data");
      const n = b.readUInt32LE(at + 4) / ((ch * bits) / 8);
      let peak = 0;
      for (let o = at + 8; o + bits / 8 <= b.length; o += bits / 8) {
        const x = bits === 32 ? b.readFloatLE(o) : b.readIntLE(o, 3) / 8388608;
        peak = Math.max(peak, Math.abs(x));
      }
      check(`export ${label}: 44.1 kHz stereo, same length, under full scale`, rate === 44100 && ch === 2 && bps === bits && fmt === code && n === frames && peak < 0.95, { rate, ch, bps, frames: n, peakDb: Math.round(2000 * Math.log10(peak)) / 100, file: dl.suggestedFilename() });
    }
    const [dl] = await Promise.all([page.waitForEvent("download"), page.getByRole("button", { name: "Report (JSON)" }).click()]);
    const rep = JSON.parse(readFileSync(await dl.path(), "utf8"));
    check("export report: parses, with both measurements and the settings", !!(rep.original && rep.spatial && rep.settings && rep.render?.engine), { lufsIn: rep.original?.lufs, lufsOut: rep.spatial?.lufs, truePeak: rep.spatial?.truePeakDb });
    check("export report: loudness within 0.5 LU, true peak at most -1 dBTP", Math.abs(rep.original.lufs - rep.spatial.lufs) < 0.5 && rep.spatial.truePeakDb <= -0.95);
    await ctx.close();
  }

  // 4. Controls: a burst of changes ends in one render with the last values; play and A/B work.
  {
    const { ctx, page, errors } = await open(DESKTOP);
    await page.goto(base);
    await settle(page);
    const slider = page.getByRole("slider", { name: "Stage width" });
    for (let v = 10; v <= 90; v += 5) {
      await slider.fill(String(v));
      await sleep(40);
    }
    await sleep(600);
    const r = await settle(page);
    const saved = await page.evaluate(() => JSON.parse(localStorage.getItem("soundstage.params") || "null"));
    check("controls: rapid changes end in one good render with the last value", !r.error && saved?.stageDeg === 90, { status: r.status, stageDeg: saved?.stageDeg });
    await page.getByRole("button", { name: "Play" }).click();
    await sleep(1500);
    const playing = await page.textContent(".status");
    // Focus is still on the Pause button here, as it is for anyone who clicked Play: the
    // shortcuts have to work from there without clicking the page first.
    await page.keyboard.press("a");
    const a = await page.getAttribute('[role="radio"].original', "aria-checked");
    await page.keyboard.press("b");
    const b = await page.getAttribute('[role="radio"].spatial', "aria-checked");
    await page.keyboard.press("t");
    const t = await page.getAttribute('[role="radio"].original', "aria-checked");
    const still = await page.textContent(".status");
    await page.getByRole("button", { name: "Pause" }).click();
    check(
      "player: plays, and A, B and T switch with focus on the play button",
      /^Playing/.test(playing ?? "") && a === "true" && b === "true" && t === "true" && /^Playing/.test(still ?? ""),
      { playing, a, b, t, still },
    );
    await page.reload();
    await settle(page);
    const kept = await page.getByRole("slider", { name: "Stage width" }).inputValue();
    check("controls: settings kept across a reload", kept === "90", { kept });
    check("controls: no errors in the console", errors.length === 0, { errors });
    await ctx.close();
  }

  // 5. Long files through the whole page: time and memory.
  for (const minutes of [10, 15]) {
    const { ctx, page, errors } = await open(DESKTOP);
    await page.goto(base);
    await settle(page);
    const buf = wavBytes({ rate: 48000, channels: 2, bits: 16, frames: 48000 * 60 * minutes, sample: mix(48000) });
    const t0 = Date.now();
    const r = await uploadAndSettle(page, `${minutes}-minutes.wav`, buf, 900_000);
    const ms = Date.now() - t0;
    check(`long file: ${minutes} minutes at 48 kHz renders`, !r.error, { status: r.status, ms, timesRealTime: Math.round(((minutes * 60_000) / ms) * 10) / 10, heapMb: await heapMb(page) });
    check(`long file: ${minutes} minutes, no errors in the console`, errors.length === 0, { errors });
    await ctx.close();
  }

  // 6. Phone under load: 4x slower CPU and a slow 4G network, first visit.
  {
    const { ctx, page } = await open(PHONE);
    const cdp = await ctx.newCDPSession(page);
    await cdp.send("Emulation.setCPUThrottlingRate", { rate: 4 });
    await cdp.send("Network.enable");
    await cdp.send("Network.emulateNetworkConditions", { offline: false, latency: 150, downloadThroughput: (1.6 * 1024 * 1024) / 8, uploadThroughput: (750 * 1024) / 8 });
    const t0 = Date.now();
    await page.goto(base);
    await page.waitForSelector("h1");
    const headingMs = Date.now() - t0;
    const r = await settle(page, 180_000);
    check("slow phone: the page shows, then the demo renders", !r.error, { headingMs, renderedMs: Date.now() - t0 });
    await ctx.close();
  }

  // 7. Offline: after one visit, the page and the engine come from the service worker.
  {
    const { ctx, page } = await open(DESKTOP);
    await page.goto(base);
    await settle(page);
    await page.evaluate(() => navigator.serviceWorker?.ready.then(() => true));
    await page.reload();
    await settle(page);
    await ctx.setOffline(true);
    await page.reload();
    const r = await settle(page, 60_000).catch((e) => ({ error: true, status: String(e).slice(0, 200) }));
    check("offline: a second visit loads and renders with no network", !r.error, { status: r.status });
    await ctx.close();
  }

  // 8. Keyboard only: controls reachable with Tab, and focus visible on each.
  {
    const { ctx, page } = await open(DESKTOP);
    await page.goto(base);
    await settle(page);
    const seen = new Set();
    const hidden = [];
    for (let i = 0; i < 60; i++) {
      await page.keyboard.press("Tab");
      const f = await page.evaluate(() => {
        const e = document.activeElement;
        if (!e || e === document.body) return null;
        const cs = getComputedStyle(e);
        return { id: `${e.tagName}:${e.getAttribute("aria-label") || e.textContent.trim().slice(0, 30)}`, visible: cs.outlineStyle !== "none" || cs.boxShadow !== "none" };
      });
      if (!f) continue;
      seen.add(f.id);
      if (!f.visible) hidden.push(f.id);
    }
    check("keyboard: controls reachable with Tab", seen.size >= 12, { reached: seen.size });
    check("keyboard: focus visible on everything reached", hidden.length === 0, { hidden: [...new Set(hidden)] });
    await ctx.close();
  }

  // 9. Theme: light on a dark system until chosen, no flash before the app starts, a toggle that
  // names what it will do, and a choice that survives a reload.
  {
    const { ctx, page, errors } = await open(DESKTOP, "dark");
    await page.addInitScript(() => {
      // Record every theme the page shows, from the first paint on.
      window.__themes = [];
      new MutationObserver(() => window.__themes.push(document.documentElement.dataset.theme)).observe(document, {
        attributes: true,
        subtree: true,
        attributeFilter: ["data-theme"],
      });
    });
    await page.goto(base);
    await settle(page);
    const first = await page.evaluate(() => ({ themes: window.__themes, label: document.querySelector('button[aria-label*="theme"]')?.getAttribute("aria-label") }));
    check("theme: light on a dark system, with no flash of dark", first.themes.every((t) => t === "light") && /dark/.test(first.label ?? ""), first);
    await page.goto(`${base}?theme=dark`);
    await settle(page);
    const forced = await page.getAttribute('button[aria-label*="theme"]', "aria-label");
    await page.click('button[aria-label*="theme"]');
    const after = await page.evaluate(() => ({ theme: document.documentElement.dataset.theme, search: location.search, label: document.querySelector('button[aria-label*="theme"]')?.getAttribute("aria-label") }));
    check("theme: the toggle names the other theme and switches to it", forced === "Use the light theme" && after.theme === "light" && after.search === "" && after.label === "Use the dark theme", { forced, ...after });
    await page.click('button[aria-label*="theme"]');
    await page.reload();
    await settle(page);
    const kept = await page.evaluate(() => document.documentElement.dataset.theme);
    check("theme: a chosen dark theme is kept across a reload", kept === "dark", { kept });
    check("theme: no errors in the console", errors.length === 0, { errors });
    await ctx.close();
  }
} catch (e) {
  check("run finished", false, { error: String(e?.stack ?? e).slice(0, 2000) });
} finally {
  await browser.close();
  preview.kill();
  writeFileSync(join(OUT, "results.json"), JSON.stringify({ failed, results }, null, 2));
  rmSync(TMP, { recursive: true, force: true });
  console.log(`${results.length - failed} passed, ${failed} failed`);
  process.exit(failed ? 1 : 0);
}
