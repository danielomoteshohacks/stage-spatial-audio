<script lang="ts">
  // SoundStage: a stereo-to-binaural workbench. One page: choose a file or a test signal, hear the
  // original and the spatial render switched sample-locked, adjust the render, read the
  // measurements, export. Everything runs in this browser; nothing is uploaded.
  import { onDestroy, onMount } from "svelte";
  import About from "./components/About.svelte";
  import Analysis from "./components/Analysis.svelte";
  import Controls from "./components/Controls.svelte";
  import DropZone from "./components/DropZone.svelte";
  import Icon from "./components/Icon.svelte";
  import Logo from "./components/Logo.svelte";
  import Waveform from "./components/Waveform.svelte";
  import { inspect, readFile, type Source } from "./lib/audio";
  import type { Analysis as AnalysisData } from "./lib/core/analysis";
  import { Cancelled, createEngine } from "./lib/core/client";
  import type { RenderReport } from "./lib/core/core";
  import { loadParams, saveParams, sameParams, type Params } from "./lib/core/params";
  import { SyncPlayer, type Side } from "./lib/engine";
  import { formatTime } from "./lib/format";
  import { computePeaks, normalisePeaks } from "./lib/peaks";
  import { SIGNALS, type Cue } from "./lib/signals";
  import { initTheme, loadChoice, saveChoice, type Theme, type ThemeChoice } from "./lib/theme";
  import { encodeWav } from "./lib/wav";

  const engine = createEngine();

  let theme: ThemeChoice = $state(loadChoice());
  // The theme on screen, which the toggle labels itself by. It can differ from `theme` on a
  // `?theme=` visit or with an old "system" choice, so it is read back from initTheme.
  let shown: Theme = $state(document.documentElement.dataset.theme === "dark" ? "dark" : "light");
  const onApply = (t: Theme) => (shown = t);
  let stopTheme = () => {};

  let source: Source | null = $state.raw(null);
  let cues: Cue[] = $state.raw([]);
  let about = $state("");
  let warnings: string[] = $state.raw([]);
  let peaks: Float32Array = $state.raw(new Float32Array(0));
  let loading = $state("");
  let error = $state("");

  let params: Params = $state.raw(loadParams());
  let rendered: Params | null = $state.raw(null);
  let progress: number | null = $state(null);
  let stage = $state<"analyse" | "render">("render");
  let before: AnalysisData | null = $state.raw(null);
  let after: AnalysisData | null = $state.raw(null);
  let report: RenderReport | null = $state.raw(null);
  let spatial: { left: Float32Array; right: Float32Array } | null = $state.raw(null);
  let ear: { fc: number[]; left: number[]; right: number[] } | null = $state.raw(null);

  let ctx: AudioContext | null = null;
  let player: SyncPlayer | null = null;
  let side: Side = $state("original");
  let playing = $state(false);
  let time = $state(0);
  let duration = $state(0);
  let raf = 0;
  let debounce: ReturnType<typeof setTimeout> | undefined;
  let job = 0;

  const ready = $derived(spatial !== null && rendered !== null);
  const stale = $derived(ready && rendered !== null && !sameParams(rendered, params));
  let status = $derived.by(() => {
    if (error) return error;
    if (loading) return loading;
    if (progress !== null) return stage === "analyse" ? "Measuring…" : `Rendering, ${Math.round(progress * 100)} percent`;
    if (!source) return "";
    const what = side === "spatial" ? "the spatial render" : "the original";
    return playing ? `Playing ${what}` : `Ready to play ${what}`;
  });

  function audio(): AudioContext {
    ctx ??= new AudioContext({ latencyHint: "playback" });
    return ctx;
  }

  function toBuffer(left: Float32Array, right: Float32Array, rate: number): AudioBuffer {
    const b = audio().createBuffer(2, left.length, rate);
    b.copyToChannel(left as Float32Array<ArrayBuffer>, 0);
    b.copyToChannel(right as Float32Array<ArrayBuffer>, 1);
    return b;
  }

  function stopPlayer() {
    cancelAnimationFrame(raf);
    player?.dispose();
    player = null;
    playing = false;
    time = 0;
  }

  /** Take a new input: a file or a generated signal. */
  // Counts inputs asked for, so a file or test signal that arrives after the listener has
  // already picked something else is dropped.
  let picks = 0;

  async function useSource(s: Source, sourceCues: Cue[], description: string) {
    job++;
    engine.cancel();
    clearTimeout(debounce);
    stopPlayer();
    error = "";
    source = s;
    cues = sourceCues;
    about = description;
    warnings = [...s.notes, ...inspect(s.left, s.right)];
    peaks = normalisePeaks(computePeaks([s.left, s.right], 1200));
    duration = s.left.length / s.rate;
    before = after = report = null;
    spatial = null;
    rendered = null;
    ear = null;
    side = "original";
    try {
      const original = toBuffer(s.left, s.right, s.rate);
      player = new SyncPlayer(audio(), { original, spatial: original, stems: {} });
      player.setSide("original");
      player.onended = () => {
        playing = false;
        time = 0;
      };
    } catch {
      error = "This browser could not prepare the audio for playback.";
      return;
    }
    await run(true);
  }

  async function pickFile(file: File) {
    const mine = ++picks;
    loading = `Reading ${file.name}…`;
    error = "";
    try {
      const s = await readFile(file, (bytes) => audio().decodeAudioData(bytes));
      if (mine !== picks) return;
      loading = "";
      await useSource(s, [], "");
    } catch (e) {
      if (mine !== picks) return;
      loading = "";
      error = e instanceof Error ? e.message : String(e);
    }
  }

  async function pickSignal(id: string) {
    if (!SIGNALS.some((x) => x.id === id)) return;
    const mine = ++picks;
    // The worker does one job at a time, so a render in flight is stopped rather than waited for.
    job++;
    engine.cancel();
    progress = null;
    loading = "Generating the test signal…";
    error = "";
    try {
      const sig = await engine.signal(id);
      if (mine !== picks) return;
      loading = "";
      await useSource(
        { name: sig.name, rate: sig.rate, left: sig.left, right: sig.right, notes: [], kind: sig.id, format: "Generated" },
        sig.cues,
        sig.about,
      );
    } catch (e) {
      if (mine !== picks || e instanceof Cancelled) return;
      loading = "";
      error = e instanceof Error ? e.message : String(e);
    }
  }

  /** Measure the original if needed, then render with the current settings and measure that. */
  async function run(first = false) {
    const s = source;
    if (!s) return;
    const mine = ++job;
    const p = params;
    error = "";
    try {
      if (!before) {
        stage = "analyse";
        progress = 0;
        const a = await engine.analyse(s.left, s.right, s.rate);
        if (mine !== job) return;
        before = a;
      }
      stage = "render";
      progress = 0;
      const out = await engine.render(s.left, s.right, s.rate, p, (f, st) => {
        if (mine !== job) return;
        stage = st;
        progress = f;
      });
      if (mine !== job) return;
      spatial = { left: out.left, right: out.right };
      after = out.analysis;
      report = out.report;
      rendered = p;
      progress = null;
      if (player) {
        await player.setSpatial(toBuffer(out.left, out.right, s.rate));
        if (first) setSide("spatial");
      }
      void loadEar(p.stageDeg, s.rate, mine);
    } catch (e) {
      if (e instanceof Cancelled || mine !== job) return;
      progress = null;
      error = e instanceof Error ? e.message : String(e);
    }
  }

  async function loadEar(az: number, rate: number, mine: number) {
    try {
      const r = await engine.ear(az, rate);
      if (mine !== job) return;
      // 1025 bins at rate/2048 Hz each, sampled at 96 log-spaced frequencies for the chart.
      const top = Math.min(20000, rate / 2);
      const fc: number[] = [], left: number[] = [], right: number[] = [];
      for (let i = 0; i < 96; i++) {
        const f = 50 * (top / 50) ** (i / 95);
        const k = Math.min(1024, Math.max(1, Math.round((f * 2048) / rate)));
        fc.push(f);
        left.push(r.left[k]);
        right.push(r.right[k]);
      }
      ear = { fc, left, right };
    } catch {
      // The plot is a nicety; the render and its measurements stand without it.
    }
  }

  function changeParams(p: Params) {
    params = p;
    saveParams(p);
    if (!source) return;
    clearTimeout(debounce);
    // A pause after the last change, so dragging a slider renders once, not forty times.
    debounce = setTimeout(() => {
      engine.cancel();
      void run();
    }, 350);
  }

  function tick() {
    if (player) time = player.currentTime;
    if (playing) raf = requestAnimationFrame(tick);
  }

  async function togglePlay() {
    if (!player) return;
    if (playing) {
      player.pause();
      playing = false;
      cancelAnimationFrame(raf);
      time = player.currentTime;
    } else {
      try {
        await player.play();
        playing = true;
        raf = requestAnimationFrame(tick);
      } catch {
        error = "This browser would not start audio. Try pressing play again.";
      }
    }
  }

  function setSide(s: Side) {
    if (s === "spatial" && !ready) return;
    side = s;
    player?.setSide(s);
  }

  async function seek(t: number) {
    if (!player) return;
    await player.seek(t);
    time = player.currentTime;
  }

  function baseName(): string {
    const n = source?.name ?? "soundstage";
    const i = n.lastIndexOf(".");
    return (i > 0 ? n.slice(0, i) : n).replace(/[\\/:*?"<>|]+/g, "_");
  }

  function download(blob: Blob, name: string) {
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = name;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 10_000);
  }

  function exportWav(format: "pcm24" | "float32") {
    if (!spatial || !source) return;
    download(encodeWav(spatial.left, spatial.right, source.rate, format), `${baseName()} (SoundStage binaural${format === "float32" ? ", float" : ""}).wav`);
  }

  function exportReport() {
    if (!source || !before) return;
    const doc = {
      tool: "SoundStage",
      engine: report?.engine ?? null,
      created: new Date().toISOString(),
      source: { name: source.name, format: source.format, sampleRate: source.rate, seconds: duration, notes: source.notes },
      settings: rendered,
      render: report,
      original: before,
      spatial: after,
    };
    // JSON has no infinities: write them as strings so "silent" and "cancels" survive.
    const json = JSON.stringify(doc, (_k, v) => (typeof v === "number" && !Number.isFinite(v) ? String(v) : v), 2);
    download(new Blob([json], { type: "application/json" }), `${baseName()} (SoundStage report).json`);
  }

  function onKey(e: KeyboardEvent) {
    if (e.defaultPrevented || e.metaKey || e.ctrlKey || e.altKey) return;
    const t = e.target as HTMLElement | null;
    // Text fields and sliders own every key, so the shortcuts stay out of their way.
    if (t?.closest("input, textarea, select, [contenteditable]")) return;
    // A button or link keeps focus after it is clicked (Play, A, B, a test signal). Space and
    // Enter belong to it, but the letter and arrow shortcuts must still work there, or the most
    // common move, click Play then press T, does nothing.
    const onControl = !!t?.closest("button, summary, a");
    if (!player) return;
    const k = e.key.toLowerCase();
    if (onControl && (k === " " || k === "enter")) return;
    if (k === " ") {
      e.preventDefault();
      void togglePlay();
    } else if (k === "a") setSide("original");
    else if (k === "b") setSide("spatial");
    else if (k === "t") setSide(side === "spatial" ? "original" : "spatial");
    else if (e.key === "ArrowLeft") void seek(Math.max(0, time - 5));
    else if (e.key === "ArrowRight") void seek(Math.min(duration, time + 5));
  }

  function cycleTheme() {
    theme = shown === "dark" ? "light" : "dark";
    saveChoice(theme);
    stopTheme();
    // A `?theme=` in the address would keep forcing the old theme, so drop it once the listener
    // has chosen for themselves.
    if (new URLSearchParams(location.search).has("theme")) {
      const url = new URL(location.href);
      url.searchParams.delete("theme");
      history.replaceState(history.state, "", url);
    }
    stopTheme = initTheme(theme, onApply);
  }

  onMount(() => {
    stopTheme = initTheme(theme, onApply);
    // Something to hear straight away: the demo groove, generated here, rendered in the
    // background while the page settles. Nothing plays until the listener presses play.
    const start = () => {
      if (!source) pickSignal("demo-groove");
    };
    if ("requestIdleCallback" in window) requestIdleCallback(start, { timeout: 800 });
    else setTimeout(start, 200);
  });

  onDestroy(() => {
    stopTheme();
    clearTimeout(debounce);
    stopPlayer();
    engine.dispose();
    void ctx?.close();
  });

  const isDark = $derived(shown === "dark");
</script>

<svelte:window onkeydown={onKey} />

<header class="top">
  <a class="brand" href="/" aria-label="SoundStage, home">
    <Logo size={30} />
    <span>SoundStage</span>
  </a>
  <nav>
    <a class="btn ghost small-btn" href="#how">How it works</a>
    <a class="btn ghost small-btn" href="https://github.com/danielomoteshohacks/stage-spatial-audio" rel="noopener">Source</a>
    <button type="button" class="btn icon ghost" aria-label={isDark ? "Use the light theme" : "Use the dark theme"} onclick={cycleTheme}>
      <Icon name={isDark ? "sun" : "moon"} />
    </button>
  </nav>
</header>

<main class="page">
  <section class="intro">
    <h1>Stereo to binaural, in your browser.</h1>
    <p class="muted">
      Put on headphones, load a mix and switch between the original and the spatial render without losing your place.
      SoundStage moves the mix out of your head and in front of you, keeps the vocal and the tone as recorded, and measures
      both versions. Nothing is uploaded.
    </p>
  </section>

  <div class="grid">
    <div class="main-col">
      <section class="card" aria-labelledby="src-h">
        <div class="card-head">
          <h2 id="src-h">Input</h2>
          {#if source}<DropZone compact onfile={pickFile} />{/if}
        </div>
        {#if !source}
          <DropZone onfile={pickFile} />
        {:else}
          <div class="file">
            <p class="name">{source.name}</p>
            <p class="faint small">{source.format} · {(source.rate / 1000).toFixed(1)} kHz · {formatTime(duration)}</p>
            {#if about}<p class="muted small">{about}</p>{/if}
            {#each warnings as w (w)}<p class="note small">{w}</p>{/each}
          </div>
        {/if}
        <div class="signals">
          <span class="faint small">Test signals</span>
          {#each SIGNALS as s (s.id)}
            <button type="button" class="chip" aria-pressed={source?.kind === s.id} onclick={() => pickSignal(s.id)}>{s.name}</button>
          {/each}
        </div>
      </section>

      <section class="card" aria-labelledby="play-h">
        <div class="card-head">
          <h2 id="play-h">Listen</h2>
          <span class="faint small"><Icon name="headphones" size={16} /> Headphones on</span>
        </div>
        {#if source}
          <Waveform {peaks} {time} {duration} {cues} {side} onseek={seek} />
          <div class="transport">
            <button type="button" class="btn icon primary play" aria-label={playing ? "Pause" : "Play"} onclick={togglePlay}>
              <Icon name={playing ? "pause" : "play"} size={22} />
            </button>
            <div class="ab" role="radiogroup" aria-label="Which version to hear">
              <button type="button" role="radio" class="side original" aria-checked={side === "original"} onclick={() => setSide("original")}>
                <span class="key">A</span> Original
              </button>
              <button type="button" role="radio" class="side spatial" aria-checked={side === "spatial"} disabled={!ready} onclick={() => setSide("spatial")}>
                <span class="key">B</span> Spatial
              </button>
            </div>
          </div>
          {#if progress !== null}
            <div class="progress" aria-hidden="true"><span style:width="{Math.round(progress * 100)}%"></span></div>
          {/if}
          {#if stale && progress === null}<p class="faint small">Settings changed; rendering again…</p>{/if}
        {:else}
          <p class="faint">Choose a file or a test signal to start.</p>
        {/if}
        <p class="status" role="status" aria-live="polite" class:err={!!error}>{status}</p>
      </section>

      <section class="card" aria-labelledby="an-h">
        <div class="card-head">
          <h2 id="an-h">Measurements</h2>
          <div class="exports">
            <button type="button" class="btn small-btn" disabled={!ready} onclick={() => exportWav("pcm24")}><Icon name="download" size={16} /> WAV, 24-bit</button>
            <button type="button" class="btn ghost small-btn" disabled={!ready} onclick={() => exportWav("float32")}>32-bit float</button>
            <button type="button" class="btn ghost small-btn" disabled={!before} onclick={exportReport}>Report (JSON)</button>
          </div>
        </div>
        {#if before}
          <Analysis {before} {after} {report} {duration} {ear} stageDeg={rendered?.stageDeg ?? params.stageDeg} />
        {:else}
          <p class="faint">Measurements appear here once the input is analysed.</p>
        {/if}
      </section>
    </div>

    <aside class="side-col">
      <section class="card sticky" aria-labelledby="ctl-h">
        <h2 id="ctl-h">Render</h2>
        <Controls {params} onchange={changeParams} />
      </section>
    </aside>
  </div>

  <section id="how" class="card how" aria-labelledby="how-h">
    <h2 id="how-h">How it works</h2>
    <About />
  </section>
</main>

<footer class="foot faint small">
  <p>SoundStage by Daniel Omotesho. Head filters from the SADIE II database (University of York, Apache 2.0).</p>
</footer>

<style>
  .top {
    position: relative;
    z-index: 2;
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: var(--gap-3);
    max-width: 1200px;
    margin: 0 auto;
    padding: max(var(--gap-3), env(safe-area-inset-top)) var(--gap-4) var(--gap-3);
  }
  .brand {
    display: inline-flex;
    align-items: center;
    gap: var(--gap-2);
    color: var(--text);
    text-decoration: none;
    font-family: var(--font-display);
    font-weight: 700;
    font-size: var(--text-lg);
    letter-spacing: -0.02em;
  }
  nav {
    display: flex;
    align-items: center;
    gap: var(--gap-1);
  }
  .small-btn {
    min-height: 36px;
    padding: 0 var(--gap-3);
    font-size: var(--text-sm);
    text-decoration: none;
  }
  @media (max-width: 520px) {
    nav .small-btn:not(:first-child) {
      display: none;
    }
  }
  .page {
    position: relative;
    z-index: 1;
    max-width: 1200px;
    margin: 0 auto;
    padding: 0 var(--gap-4) var(--gap-7);
  }
  .intro {
    max-width: 720px;
    padding: var(--gap-5) 0 var(--gap-5);
  }
  h1 {
    font-size: var(--text-hero);
    margin-bottom: var(--gap-3);
  }
  .grid {
    display: grid;
    gap: var(--gap-4);
  }
  @media (min-width: 960px) {
    .grid {
      grid-template-columns: minmax(0, 1fr) 340px;
      align-items: start;
    }
    .sticky {
      position: sticky;
      top: var(--gap-4);
    }
  }
  .main-col,
  .side-col {
    display: grid;
    gap: var(--gap-4);
    min-width: 0;
  }
  .card {
    background: var(--surface);
    border: 1px solid var(--hairline);
    border-radius: var(--radius-lg);
    box-shadow: var(--shadow-1);
    padding: var(--gap-5);
    min-width: 0;
  }
  h2 {
    font-size: var(--text-lg);
    letter-spacing: -0.02em;
  }
  .card-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    flex-wrap: wrap;
    gap: var(--gap-3);
    margin-bottom: var(--gap-4);
  }
  .card-head .faint {
    display: inline-flex;
    align-items: center;
    gap: 6px;
  }
  .file .name {
    font-weight: 600;
    overflow-wrap: anywhere;
  }
  .file p + p {
    margin-top: var(--gap-1);
  }
  .note {
    color: var(--review);
  }
  .signals {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: var(--gap-2);
    margin-top: var(--gap-4);
  }
  .transport {
    display: flex;
    align-items: center;
    gap: var(--gap-4);
    margin-top: var(--gap-4);
    flex-wrap: wrap;
  }
  .play {
    width: 56px;
    height: 56px;
  }
  .ab {
    display: inline-flex;
    padding: 4px;
    gap: 4px;
    background: var(--surface-2);
    border-radius: var(--radius-pill);
    border: 1px solid var(--hairline);
  }
  .side {
    display: inline-flex;
    align-items: center;
    gap: var(--gap-2);
    min-height: 44px;
    padding: 0 var(--gap-4);
    border: 0;
    border-radius: var(--radius-pill);
    background: transparent;
    font-weight: 600;
    color: var(--text-2);
    transition: background var(--dur-1) var(--ease), color var(--dur-1) var(--ease);
  }
  .side .key {
    font-size: var(--text-xs);
    border: 1px solid currentColor;
    border-radius: 5px;
    padding: 0 5px;
    opacity: 0.7;
  }
  .side.original[aria-checked="true"] {
    background: var(--coral);
    color: #fff;
  }
  .side.spatial[aria-checked="true"] {
    background: var(--lagoon);
    color: var(--accent-ink);
  }
  :global([data-theme="dark"]) .side.original[aria-checked="true"] {
    color: #2a0c05;
  }
  .side:disabled {
    opacity: 0.45;
    cursor: default;
  }
  .progress {
    height: 4px;
    border-radius: 2px;
    background: var(--surface-3);
    overflow: hidden;
    margin-top: var(--gap-4);
  }
  .progress span {
    display: block;
    height: 100%;
    background: var(--lagoon);
    transition: width 120ms linear;
  }
  .status {
    min-height: 1.5em;
    margin-top: var(--gap-3);
    font-size: var(--text-sm);
    color: var(--text-2);
  }
  .status.err {
    color: var(--fail);
  }
  .exports {
    display: flex;
    flex-wrap: wrap;
    gap: var(--gap-2);
  }
  .how {
    margin-top: var(--gap-4);
    max-width: 860px;
  }
  .how h2 {
    margin-bottom: var(--gap-4);
  }
  .foot {
    position: relative;
    z-index: 1;
    max-width: 1200px;
    margin: 0 auto;
    padding: 0 var(--gap-4) max(var(--gap-6), env(safe-area-inset-bottom));
  }
</style>
