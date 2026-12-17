<script lang="ts">
  // A small line chart over frequency (log axis, 20 Hz to 20 kHz) for per-band measurements.
  // Lines, not bars, so two or three series compare at a glance; the colours are the page's own
  // original (coral) and spatial (lagoon) and a neutral for anything else.
  export interface Series {
    label: string;
    values: number[];
    tone: "original" | "spatial" | "left" | "right" | "neutral";
    dashed?: boolean;
  }

  let {
    title,
    fc,
    series,
    unit,
    yMin,
    yMax,
    zero = false,
  }: { title: string; fc: number[]; series: Series[]; unit: string; yMin?: number; yMax?: number; zero?: boolean } = $props();

  const W = 320, H = 150, L = 34, R = 8, T = 8, B = 22;
  const fx = (f: number) => L + ((Math.log10(f) - Math.log10(20)) / (Math.log10(20000) - Math.log10(20))) * (W - L - R);

  const range = $derived.by(() => {
    let lo = Infinity, hi = -Infinity;
    for (const s of series) for (const v of s.values) if (Number.isFinite(v)) { lo = Math.min(lo, v); hi = Math.max(hi, v); }
    if (!Number.isFinite(lo)) { lo = 0; hi = 1; }
    lo = yMin ?? lo;
    hi = yMax ?? hi;
    if (hi - lo < 1e-6) { lo -= 1; hi += 1; }
    // Round outward to a step that gives three to five gridlines.
    const span = hi - lo;
    const step = [0.1, 0.2, 0.25, 0.5, 1, 2, 5, 10, 20].find((s) => span / s <= 5) ?? 20;
    return { lo: Math.floor(lo / step) * step, hi: Math.ceil(hi / step) * step, step };
  });
  const fy = (v: number) => T + (1 - (v - range.lo) / (range.hi - range.lo)) * (H - T - B);
  const ticks = $derived.by(() => {
    const out: number[] = [];
    for (let v = range.lo; v <= range.hi + 1e-9; v += range.step) out.push(Math.round(v * 100) / 100);
    return out;
  });
  const path = (values: number[]) => {
    let d = "", pen = false;
    values.forEach((v, i) => {
      if (!Number.isFinite(v) || i >= fc.length) { pen = false; return; }
      const y = Math.min(H - B, Math.max(T, fy(v)));
      d += `${pen ? "L" : "M"}${fx(fc[i]).toFixed(1)} ${y.toFixed(1)} `;
      pen = true;
    });
    return d;
  };
  const summary = $derived(
    `${title}. ` + series.map((s) => {
      const fin = s.values.filter(Number.isFinite);
      // Described as drawn: a value off the chart reads "below" or "above" its edge.
      const say = (v: number) => (v < range.lo ? `below ${range.lo}` : v > range.hi ? `above ${range.hi}` : v.toFixed(1));
      return fin.length ? `${s.label}: ${say(Math.min(...fin))} to ${say(Math.max(...fin))} ${unit}` : `${s.label}: no data`;
    }).join("; "),
  );
</script>

<figure>
  <figcaption>{title}</figcaption>
  <svg viewBox="0 0 {W} {H}" role="img" aria-label={summary}>
    {#each ticks as t (t)}
      <line x1={L} x2={W - R} y1={fy(t)} y2={fy(t)} class:zeroline={zero && t === 0} class="grid" />
      <text x={L - 4} y={fy(t) + 3} class="ylab">{t}</text>
    {/each}
    {#each [100, 1000, 10000] as f (f)}
      <line x1={fx(f)} x2={fx(f)} y1={T} y2={H - B} class="grid" />
      <text x={fx(f)} y={H - 6} class="xlab">{f >= 1000 ? `${f / 1000}k` : f}</text>
    {/each}
    <text x={W - R} y={H - 6} class="xlab end">Hz</text>
    {#each series as s (s.label)}
      <path d={path(s.values)} class="line {s.tone}" class:dashed={s.dashed} />
    {/each}
  </svg>
  <ul class="legend">
    {#each series as s (s.label)}
      <li><span class="key {s.tone}" class:dashed={s.dashed}></span>{s.label}</li>
    {/each}
    <li class="unit">{unit}</li>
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
  .ylab,
  .xlab {
    font-size: 9px;
    fill: var(--text-3);
  }
  .ylab {
    text-anchor: end;
  }
  .xlab {
    text-anchor: middle;
  }
  .xlab.end {
    text-anchor: end;
  }
  .line {
    fill: none;
    stroke-width: 2;
    stroke-linejoin: round;
    stroke-linecap: round;
  }
  .original { stroke: var(--coral); background: var(--coral); }
  .spatial { stroke: var(--lagoon); background: var(--lagoon); }
  .left { stroke: var(--lagoon); background: var(--lagoon); }
  .right { stroke: var(--coral); background: var(--coral); }
  .neutral { stroke: var(--text-3); background: var(--text-3); }
  .dashed {
    stroke-dasharray: 4 3;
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
  .key.dashed {
    background: none;
    border-top: 2px dashed;
    height: 0;
  }
  .key.dashed.original { border-color: var(--coral); }
  .key.dashed.spatial, .key.dashed.left { border-color: var(--lagoon); }
  .key.dashed.right { border-color: var(--coral); }
  .key.dashed.neutral { border-color: var(--text-3); }
  .unit {
    margin-left: auto;
    color: var(--text-3);
  }
</style>
