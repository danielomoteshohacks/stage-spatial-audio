<script lang="ts">
  // The track as a waveform with the playhead. The drawing is a canvas; on top of it sits a
  // native range input stretched over the whole area and drawn invisible, so clicking, dragging,
  // the keyboard and screen readers all seek the way the platform does.
  import { formatPrecise, formatTime } from "../lib/format";
  import type { Cue } from "../lib/signals";

  let {
    peaks,
    time,
    duration,
    cues = [],
    side,
    onseek,
  }: {
    peaks: Float32Array;
    time: number;
    duration: number;
    cues?: Cue[];
    side: "original" | "spatial";
    onseek: (t: number) => void;
  } = $props();

  let wrap: HTMLDivElement | undefined = $state();
  let canvas: HTMLCanvasElement | undefined = $state();
  let width = $state(0);
  let dragging = $state(false);
  let drag = $state(0);
  const shown = $derived(dragging ? drag : time);
  const cue = $derived.by(() => {
    let c: Cue | null = null;
    for (const x of cues) if (x.at <= shown + 0.01) c = x;
    return c;
  });

  $effect(() => {
    if (!wrap) return;
    const ro = new ResizeObserver(() => (width = wrap?.clientWidth ?? 0));
    ro.observe(wrap);
    return () => ro.disconnect();
  });

  $effect(() => {
    // Redraw whenever any of these change.
    const p = peaks, t = shown, w = width, s = side, d = duration;
    if (!canvas || w === 0) return;
    const dpr = Math.min(2, window.devicePixelRatio || 1);
    const h = 96;
    canvas.width = Math.round(w * dpr);
    canvas.height = Math.round(h * dpr);
    const g = canvas.getContext("2d");
    if (!g) return;
    const css = getComputedStyle(canvas);
    const played = css.getPropertyValue(s === "spatial" ? "--lagoon" : "--coral").trim() || "#07756a";
    // The unplayed part in the caption colour at half strength: visible on both themes, and
    // still clearly behind the played part.
    const rest = css.getPropertyValue("--text-3").trim() || "#5f6378";
    const head = css.getPropertyValue("--text").trim() || "#14162b";
    g.setTransform(dpr, 0, 0, dpr, 0, 0);
    g.clearRect(0, 0, w, h);
    const bars = Math.max(1, Math.floor(w / 3));
    const at = d > 0 ? (t / d) * w : 0;
    for (let i = 0; i < bars; i++) {
      const v = p.length ? p[Math.min(p.length - 1, Math.floor((i / bars) * p.length))] : 0;
      const bh = Math.max(2, v * (h - 8));
      const x = i * 3;
      g.fillStyle = x < at ? played : rest;
      g.globalAlpha = x < at ? 1 : 0.5;
      g.fillRect(x, (h - bh) / 2, 2, bh);
    }
    g.globalAlpha = 1;
    if (d > 0) {
      g.fillStyle = css.getPropertyValue("--text-3").trim() || "#5f6378";
      for (const c of cues) g.fillRect(Math.round((c.at / d) * w), h - 6, 1, 6);
      g.fillStyle = head;
      g.fillRect(Math.round(at) - 1, 0, 2, h);
    }
  });
</script>

<div class="wave" bind:this={wrap}>
  <canvas bind:this={canvas} style:height="96px" aria-hidden="true"></canvas>
  <input
    type="range"
    min="0"
    max={Math.max(duration, 0.01)}
    step="0.01"
    value={shown}
    aria-label="Playback position"
    aria-valuetext="{formatTime(shown)} of {formatTime(duration)}"
    oninput={(e) => {
      dragging = true;
      drag = Number((e.currentTarget as HTMLInputElement).value);
    }}
    onchange={(e) => {
      dragging = false;
      onseek(Number((e.currentTarget as HTMLInputElement).value));
    }}
  />
</div>
<div class="times">
  <span class="mono">{formatPrecise(shown)}</span>
  {#if cue}<span class="cue">{cue.label}</span>{/if}
  <span class="mono">{formatPrecise(duration)}</span>
</div>

<style>
  .wave {
    position: relative;
    height: 96px;
  }
  canvas {
    display: block;
    width: 100%;
  }
  input {
    position: absolute;
    inset: 0;
    width: 100%;
    height: 100%;
    margin: 0;
    opacity: 0;
    cursor: pointer;
  }
  .wave:has(input:focus-visible) {
    outline: 2px solid var(--accent);
    outline-offset: 4px;
    border-radius: 6px;
  }
  .times {
    display: flex;
    justify-content: space-between;
    gap: var(--gap-3);
    margin-top: var(--gap-2);
    font-size: var(--text-sm);
    color: var(--text-2);
  }
  .cue {
    text-align: center;
    color: var(--text);
    font-weight: 600;
  }
  .mono {
    font-variant-numeric: tabular-nums;
  }
</style>
