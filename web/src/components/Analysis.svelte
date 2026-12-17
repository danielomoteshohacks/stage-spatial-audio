<script lang="ts">
  // Measurements of the original and the spatial render side by side, from the core's analysis
  // pass (the same code the unit tests check against the EBU test signals).
  import type { Analysis } from "../lib/core/analysis";
  import type { RenderReport } from "../lib/core/core";
  import BandChart from "./BandChart.svelte";
  import ItdChart from "./ItdChart.svelte";

  let {
    before,
    after,
    report,
    duration,
    ear,
    stageDeg,
  }: {
    before: Analysis;
    after: Analysis | null;
    report: RenderReport | null;
    duration: number;
    ear: { fc: number[]; left: number[]; right: number[] } | null;
    stageDeg: number;
  } = $props();

  const f = (v: number | undefined, digits = 1, unit = "") => {
    if (v === undefined || Number.isNaN(v)) return "–";
    if (v === -Infinity) return "silent";
    if (v === Infinity) return "cancels";
    const s = v.toFixed(digits);
    return `${s === `-${(0).toFixed(digits)}` ? (0).toFixed(digits) : s}${unit ? ` ${unit}` : ""}`;
  };
  // A change that rounds to zero is shown as 0, without a sign: "-0.00" reads as a real decrease.
  const delta = (a: number, b: number | undefined, digits = 1) => {
    if (b === undefined || !Number.isFinite(a) || !Number.isFinite(b)) return "";
    const s = (b - a).toFixed(digits);
    if (Number(s) === 0) return (0).toFixed(digits);
    return b > a ? `+${s}` : s;
  };

  type Row = { label: string; hint: string; get: (a: Analysis) => number; digits?: number; unit?: string; diff?: boolean };
  const rows: Row[] = [
    { label: "Integrated loudness", hint: "ITU-R BS.1770-4, gated", get: (a) => a.lufs, unit: "LUFS", diff: true },
    { label: "Loudness range", hint: "EBU Tech 3342", get: (a) => a.lra, unit: "LU", diff: true },
    { label: "True peak", hint: "4x oversampled", get: (a) => a.truePeakDb, unit: "dBTP", diff: true },
    { label: "Left-right correlation", hint: "1 is mono, 0 unrelated, below 0 out of phase", get: (a) => a.correlation, digits: 2, diff: true },
    { label: "Side to mid", hint: "how wide the mix is", get: (a) => a.sideMidDb, unit: "dB", diff: true },
    { label: "Mono fold-down loss", hint: "what summing to mono costs", get: (a) => a.monoLossLu, unit: "LU", diff: true },
    { label: "Interaural correlation", hint: "IACC within ±1 ms; lower is more spacious", get: (a) => a.iacc, digits: 2, diff: true },
    { label: "Its lag", hint: "positive when the left ear leads", get: (a) => a.iaccLagMs, digits: 2, unit: "ms", diff: true },
    { label: "Time-difference spread", hint: "short-term ITD, 200 Hz to 1.6 kHz; 0 for a mix panned by level", get: (a) => a.itdSpreadMs * 1000, digits: 0, unit: "µs", diff: true },
    { label: "Samples at full scale", hint: "both channels", get: (a) => a.clipped, digits: 0 },
  ];

  // Mean power of the two channels per band. A band with no level stays non-finite, so the
  // chart leaves a gap rather than drawing a floor value as if it were measured.
  const power = (l: number[], r: number[]) =>
    l.map((v, i) => {
      const p = (10 ** (v / 10) + 10 ** (r[i] / 10)) / 2;
      return p > 0 ? 10 * Math.log10(p) : NaN;
    });
  const levelBefore = $derived(power(before.levelL, before.levelR));
  const levelAfter = $derived(after ? power(after.levelL, after.levelR) : []);
  // Band levels relative to the original's loudest band, so the chart reads as a balance.
  const ref = $derived(Math.max(...levelBefore.filter(Number.isFinite), -200));
</script>

<div class="table" role="table" aria-label="Measurements, original and spatial">
  <div class="tr head" role="row">
    <span role="columnheader">Measure</span>
    <span role="columnheader" class="o">Original</span>
    <span role="columnheader" class="s">Spatial</span>
    <span role="columnheader">Change</span>
  </div>
  {#each rows as r (r.label)}
    <div class="tr" role="row">
      <span role="rowheader"><span class="label">{r.label}</span><span class="hint">{r.hint}</span></span>
      <span role="cell" class="num">{f(r.get(before), r.digits ?? 1, r.unit)}</span>
      <span role="cell" class="num">{after ? f(r.get(after), r.digits ?? 1, r.unit) : "…"}</span>
      <span role="cell" class="num faint">{r.diff ? delta(r.get(before), after ? r.get(after) : undefined, r.digits ?? 1) : ""}</span>
    </div>
  {/each}
</div>

{#if report}
  <dl class="report">
    <div><dt>Loudness gain applied</dt><dd>{f(report.gainDb, 1, "dB")}</dd></div>
    <div><dt>Limiter, deepest</dt><dd>{f(report.limiterDb, 1, "dB")}</dd></div>
    <div><dt>Side lift, mean / most</dt><dd>{f(report.meanSideLiftDb)} / {f(report.maxSideLiftDb, 1, "dB")}</dd></div>
    <div><dt>Tone correction range</dt><dd>{f(report.minEqDb)} to {f(report.maxEqDb, 1, "dB")}</dd></div>
    <div><dt>Render time</dt><dd>{f(report.seconds, 2, "s")}{report.seconds > 0 ? `, ${Math.round(duration / report.seconds)}x real time` : ""}</dd></div>
  </dl>
{/if}

<div class="charts">
  <ItdChart before={before.itdHist} after={after?.itdHist ?? null} />
  <BandChart
    title="Level by band"
    unit="dB re loudest band"
    fc={before.fc}
    series={[
      { label: "Original", values: levelBefore.map((v) => v - ref), tone: "original" },
      ...(after ? [{ label: "Spatial", values: levelAfter.map((v) => v - ref), tone: "spatial" as const }] : []),
    ]}
    yMin={-60}
    yMax={6}
  />
  <BandChart
    title="Level difference between the channels"
    unit="dB, left minus right"
    fc={before.fc}
    zero
    series={[
      { label: "Original", values: before.ild, tone: "original" },
      ...(after ? [{ label: "Spatial", values: after.ild, tone: "spatial" as const }] : []),
    ]}
  />
  <BandChart
    title="Coherence between the channels"
    unit="(1 means identical)"
    fc={before.fc}
    yMin={0}
    yMax={1}
    series={[
      { label: "Original", values: before.coherence, tone: "original" },
      ...(after ? [{ label: "Spatial", values: after.coherence, tone: "spatial" as const }] : []),
    ]}
  />
  {#if ear}
    <BandChart
      title="Head filter for a source {Math.round(stageDeg)}° left"
      unit="dB"
      fc={ear.fc}
      series={[
        { label: "Left ear (near)", values: ear.left, tone: "left" },
        { label: "Right ear (far)", values: ear.right, tone: "right" },
      ]}
    />
  {/if}
</div>

<style>
  .table {
    display: grid;
    font-size: var(--text-sm);
  }
  .tr {
    display: grid;
    grid-template-columns: minmax(0, 1.6fr) repeat(2, minmax(0, 1fr)) minmax(0, 0.7fr);
    gap: var(--gap-2);
    padding: var(--gap-2) 0;
    border-bottom: 1px solid var(--hairline);
    align-items: baseline;
  }
  .tr.head {
    font-size: var(--text-xs);
    text-transform: uppercase;
    letter-spacing: 0.06em;
    color: var(--text-3);
    font-weight: 600;
  }
  .o {
    color: var(--coral);
  }
  .s {
    color: var(--lagoon);
  }
  .label {
    display: block;
    font-weight: 600;
  }
  .hint {
    display: block;
    font-size: var(--text-xs);
    color: var(--text-3);
  }
  .num {
    font-variant-numeric: tabular-nums;
  }
  .report {
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(150px, 1fr));
    gap: var(--gap-3);
    margin: var(--gap-4) 0 0;
  }
  .report div {
    background: var(--surface-2);
    border-radius: var(--radius-sm);
    padding: var(--gap-2) var(--gap-3);
  }
  dt {
    font-size: var(--text-xs);
    color: var(--text-3);
  }
  dd {
    margin: 0;
    font-weight: 600;
    font-variant-numeric: tabular-nums;
  }
  .charts {
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(260px, 1fr));
    gap: var(--gap-5);
    margin-top: var(--gap-5);
  }
</style>
