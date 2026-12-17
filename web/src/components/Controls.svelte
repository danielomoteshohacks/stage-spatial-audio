<script lang="ts">
  // The render settings. Each change goes back to the page, which re-renders after a short pause
  // (a full song renders in a few seconds, so there is no Apply button to forget).
  import { DEFAULTS, RANGES, sameParams, type Params } from "../lib/core/params";
  import StageDiagram from "./StageDiagram.svelte";

  let { params, onchange }: { params: Params; onchange: (p: Params) => void } = $props();

  const set = <K extends keyof Params>(k: K, v: Params[K]) => onchange({ ...params, [k]: v });
  const num = (e: Event) => Number((e.currentTarget as HTMLInputElement).value);
  const isDefault = $derived(sameParams(params, DEFAULTS));
</script>

<StageDiagram stageDeg={params.stageDeg} ambienceDeg={params.ambienceDeg} ambience={params.ambience} centreFlat={params.centreMode === 0} />

<div class="rows">
  <label class="row">
    <span class="name">Stage width</span>
    <span class="val">{params.stageDeg}°</span>
    <input type="range" {...RANGES.stageDeg} value={params.stageDeg} oninput={(e) => set("stageDeg", num(e))} />
    <span class="hint">Where hard-left and hard-right content lands. Loudspeakers in a studio sit at 30°.</span>
  </label>

  <label class="row">
    <span class="name">Room amount</span>
    <span class="val">{Math.round(params.ambience * 100)}%</span>
    <input type="range" {...RANGES.ambience} value={params.ambience} oninput={(e) => set("ambience", num(e))} />
    <span class="hint">How much of the reverb and other uncorrelated sound moves round the head.</span>
  </label>

  <label class="row">
    <span class="name">Room angle</span>
    <span class="val">{params.ambienceDeg}°</span>
    <input type="range" {...RANGES.ambienceDeg} value={params.ambienceDeg} oninput={(e) => set("ambienceDeg", num(e))} />
    <span class="hint">Where that room sound lands. Past 90° is behind you.</span>
  </label>

  <fieldset class="row">
    <legend class="name">Centre</legend>
    <div class="seg" role="group">
      <button type="button" class="chip" aria-pressed={params.centreMode === 0} onclick={() => set("centreMode", 0)}>As mixed</button>
      <button type="button" class="chip" aria-pressed={params.centreMode === 1} onclick={() => set("centreMode", 1)}>Placed in front</button>
    </div>
    <span class="hint">
      {params.centreMode === 0
        ? "The vocal, bass and kick stay exactly as the record has them, between the ears."
        : "The centre goes through the head filter at 0°: more out of the head, slightly coloured."}
    </span>
  </fieldset>
</div>

<details>
  <summary>Fine control</summary>
  <div class="rows">
    <label class="row">
      <span class="name">Bass kept as mixed below</span>
      <span class="val">{params.crossoverHz === 0 ? "Off" : `${params.crossoverHz} Hz`}</span>
      <input type="range" {...RANGES.crossoverHz} value={params.crossoverHz} oninput={(e) => set("crossoverHz", num(e))} />
      <span class="hint">Low bass carries little direction and a head filter only muddies it.</span>
    </label>

    <label class="row">
      <span class="name">Centre strictness</span>
      <span class="val">{Math.round(params.centreStrict * 100)}%</span>
      <input type="range" {...RANGES.centreStrict} value={params.centreStrict} oninput={(e) => set("centreStrict", num(e))} />
      <span class="hint">Higher keeps only sound that is truly identical on both sides as centre; more goes to the sides.</span>
    </label>

    <label class="row">
      <span class="name">True-peak ceiling</span>
      <span class="val">{params.ceilingDb.toFixed(1)} dBTP</span>
      <input type="range" {...RANGES.ceilingDb} value={params.ceilingDb} oninput={(e) => set("ceilingDb", num(e))} />
    </label>

    <label class="toggle">
      <input type="checkbox" checked={params.widthMatch} onchange={(e) => set("widthMatch", (e.currentTarget as HTMLInputElement).checked)} />
      <span><strong>Never narrower than the record.</strong> Lifts the sides band by band where the head filters would narrow the mix.</span>
    </label>
    <label class="toggle">
      <input type="checkbox" checked={params.timbreMatch} onchange={(e) => set("timbreMatch", (e.currentTarget as HTMLInputElement).checked)} />
      <span><strong>Keep the tonal balance.</strong> Undoes the head filters' colour, third-octave by third-octave.</span>
    </label>
    <label class="toggle">
      <input type="checkbox" checked={params.loudnessMatch} onchange={(e) => set("loudnessMatch", (e.currentTarget as HTMLInputElement).checked)} />
      <span><strong>Match loudness.</strong> Same integrated loudness as the record, so A/B compares space, not level.</span>
    </label>
  </div>
</details>

<button type="button" class="btn ghost reset" disabled={isDefault} onclick={() => onchange({ ...DEFAULTS })}>Reset to defaults</button>

<style>
  .rows {
    display: grid;
    gap: var(--gap-4);
    margin-top: var(--gap-4);
  }
  .row {
    display: grid;
    grid-template-columns: 1fr auto;
    gap: 2px var(--gap-3);
    border: 0;
    padding: 0;
    margin: 0;
    min-width: 0;
  }
  .name {
    font-weight: 600;
    font-size: var(--text-sm);
    padding: 0;
  }
  .val {
    font-size: var(--text-sm);
    color: var(--text-2);
    font-variant-numeric: tabular-nums;
  }
  .row input[type="range"],
  .row .seg,
  .row .hint {
    grid-column: 1 / -1;
  }
  input[type="range"] {
    width: 100%;
    min-height: 32px;
    margin: 0;
  }
  .hint {
    font-size: var(--text-xs);
    color: var(--text-3);
  }
  .seg {
    display: flex;
    flex-wrap: wrap;
    gap: var(--gap-2);
    margin: var(--gap-1) 0;
  }
  details {
    margin-top: var(--gap-5);
    border-top: 1px solid var(--hairline);
    padding-top: var(--gap-3);
  }
  summary {
    cursor: pointer;
    font-weight: 600;
    font-size: var(--text-sm);
    min-height: 32px;
    display: flex;
    align-items: center;
  }
  .toggle {
    display: grid;
    grid-template-columns: auto 1fr;
    gap: var(--gap-3);
    align-items: start;
    font-size: var(--text-sm);
    color: var(--text-2);
  }
  .toggle input {
    width: 20px;
    height: 20px;
    margin: 2px 0 0;
    accent-color: var(--accent);
  }
  .toggle strong {
    color: var(--text);
  }
  .reset {
    margin-top: var(--gap-3);
    padding: 0 var(--gap-3);
  }
</style>
