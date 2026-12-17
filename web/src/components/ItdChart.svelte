<script lang="ts">
  // Where the short-term time differences between the channels fall, original against render.
  // A stereo mix panned by level has them all at 0; a binaural render moves the panned sound to
  // the delays a head gives it (about 0.25 ms at 30 degrees). Drawn as two step outlines on one
  // axis so both stay readable where they overlap.
  import { ITD_BINS, ITD_STEP_MS } from "../lib/core/analysis";

  let { before, after }: { before: number[]; after: number[] | null } = $props();

  const W = 320, H = 150, L = 34, R = 8, T = 8, B = 30;
  const half = Math.floor(ITD_BINS / 2);
  const span = (half + 0.5) * ITD_STEP_MS;
  const fx = (ms: number) => L + ((ms + span) / (2 * span)) * (W - L - R);
  const top = $derived(Math.max(0.05, ...before, ...(after ?? [])));
  const fy = (v: number) => T + (1 - v / top) * (H - T - B);
  const outline = (h: number[]) => {
    let d = `M${fx(-span).toFixed(1)} ${fy(0).toFixed(1)}`;
    h.forEach((v, i) => {
      const x0 = fx((i - half - 0.5) * ITD_STEP_MS), x1 = fx((i - half + 0.5) * ITD_STEP_MS), y = fy(v);
      d += ` L${x0.toFixed(1)} ${y.toFixed(1)} L${x1.toFixed(1)} ${y.toFixed(1)}`;
    });
    return `${d} L${fx(span).toFixed(1)} ${fy(0).toFixed(1)}`;
  };
  // Share of energy more than 0.1 ms from zero: the plain-words reading of the chart.
  const off = (h: number[]) => h.reduce((s, v, i) => s + (Math.abs((i - half) * ITD_STEP_MS) > 0.1 ? v : 0), 0);
  const summary = $derived(
    `Time difference between the channels, 200 Hz to 1.6 kHz. Original: ${Math.round(off(before) * 100)} percent of the energy more than 0.1 ms from zero.` +
      (after ? ` Spatial: ${Math.round(off(after) * 100)} percent.` : ""),
  );
</script>

<figure>
  <figcaption>Time difference between the channels</figcaption>
  <svg viewBox="0 0 {W} {H}" role="img" aria-label={summary}>
    {#each [-0.8, -0.4, 0, 0.4, 0.8] as ms (ms)}
      <line x1={fx(ms)} x2={fx(ms)} y1={T} y2={H - B} class="grid" class:zeroline={ms === 0} />
      <text x={fx(ms)} y={H - B + 11} class="xlab">{ms}</text>
    {/each}
    <line x1={L} x2={W - R} y1={fy(0)} y2={fy(0)} class="grid" />
    <text x={L} y={H - 4} class="xlab start">right ear first</text>
    <text x={W - R} y={H - 4} class="xlab end">left ear first</text>
    <path d={outline(before)} class="line original" />
    {#if after}<path d={outline(after)} class="line spatial" />{/if}
  </svg>
  <ul class="legend">
    <li><span class="key original"></span>Original</li>
    {#if after}<li><span class="key spatial"></span>Spatial</li>{/if}
    <li class="unit">ms, short-term, 200 Hz to 1.6 kHz</li>
  </ul>
</figure>

<style>
  figure {
    margin: 0;
  }
  figcaption {
    font-weight: 600;
    font-size: var(--text-sm);
    margin-bottom: var(--gap-1);
  }
  svg {
    width: 100%;
    display: block;
  }
  .grid {
    stroke: var(--hairline);
  }
  .zeroline {
    stroke: var(--hairline-strong);
  }
  .xlab {
    font-size: 9px;
    fill: var(--text-3);
    text-anchor: middle;
  }
  .xlab.start {
    text-anchor: start;
  }
  .xlab.end {
    text-anchor: end;
  }
  .line {
    fill: none;
    stroke-width: 2;
    stroke-linejoin: round;
  }
  .original {
    stroke: var(--coral);
    background: var(--coral);
  }
  .spatial {
    stroke: var(--lagoon);
    background: var(--lagoon);
  }
  .legend {
    display: flex;
    flex-wrap: wrap;
    gap: var(--gap-1) var(--gap-3);
    list-style: none;
    padding: 0;
    margin: var(--gap-1) 0 0;
    font-size: var(--text-xs);
    color: var(--text-2);
  }
  .legend li {
    display: inline-flex;
    align-items: center;
    gap: 6px;
  }
  .key {
    width: 14px;
    height: 3px;
    border-radius: 2px;
  }
  .unit {
    color: var(--text-3);
  }
</style>
