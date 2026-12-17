<script lang="ts">
  // A top-down sketch of where the render puts things: the listener's head in the middle, nose
  // up; the mix's left and right sides at the stage angle; the room at the ambience angle; the
  // centre straight ahead. It redraws as the sliders move, so a setting reads as a place.
  let {
    stageDeg,
    ambienceDeg,
    ambience,
    centreFlat,
  }: { stageDeg: number; ambienceDeg: number; ambience: number; centreFlat: boolean } = $props();

  const cx = 120, cy = 108, r = 78;
  // Angles are positive to the listener's left, as in the head filter data.
  const pt = (deg: number, rad = r) => {
    const a = (deg * Math.PI) / 180;
    return { x: cx - rad * Math.sin(a), y: cy - rad * Math.cos(a) };
  };
  const sl = $derived(pt(stageDeg));
  const sr = $derived(pt(-stageDeg));
  const al = $derived(pt(ambienceDeg));
  const ar = $derived(pt(-ambienceDeg));
  const front = pt(0, r);
  const arc = $derived.by(() => {
    const a = pt(stageDeg), b = pt(-stageDeg);
    return `M ${a.x} ${a.y} A ${r} ${r} 0 0 1 ${b.x} ${b.y}`;
  });
  const roomOpacity = $derived(0.25 + 0.75 * ambience);
</script>

<svg viewBox="0 0 240 216" role="img" aria-label="Stage: the mix's sides at {Math.round(stageDeg)} degrees either side, the room at {Math.round(ambienceDeg)} degrees, the centre {centreFlat ? 'left as mixed' : 'placed in front'}">
  <circle {cx} {cy} {r} class="ring" />
  <path d={arc} class="stage" />
  <!-- Head: a circle with a nose pointing forward, and the two ears. -->
  <circle {cx} {cy} r="15" class="head" />
  <path d="M {cx - 5} {cy - 14} L {cx} {cy - 22} L {cx + 5} {cy - 14}" class="head" />
  <rect x={cx - 19} y={cy - 5} width="5" height="10" rx="2" class="ear" />
  <rect x={cx + 14} y={cy - 5} width="5" height="10" rx="2" class="ear" />

  <g class="room" style:opacity={roomOpacity}>
    <circle cx={al.x} cy={al.y} r="9" />
    <circle cx={ar.x} cy={ar.y} r="9" />
  </g>
  <g class="side">
    <circle cx={sl.x} cy={sl.y} r="10" />
    <circle cx={sr.x} cy={sr.y} r="10" />
  </g>
  <circle cx={front.x} cy={front.y} r="8" class="centre" class:flat={centreFlat} />

  <text x={sl.x} y={sl.y + 3.5} class="in">L</text>
  <text x={sr.x} y={sr.y + 3.5} class="in">R</text>
  <text x={front.x} y={front.y - 14} class="lab">{centreFlat ? "Centre, as mixed" : "Centre"}</text>
  <text x={cx} y={cy + r + 22} class="lab">Room at {Math.round(ambienceDeg)}°, sides at {Math.round(stageDeg)}°</text>
</svg>

<style>
  svg {
    width: 100%;
    max-width: 300px;
    display: block;
    margin: 0 auto;
  }
  .ring {
    fill: none;
    stroke: var(--hairline-strong);
    stroke-dasharray: 3 5;
  }
  .stage {
    fill: none;
    stroke: var(--lagoon);
    stroke-width: 3;
    stroke-linecap: round;
    opacity: 0.45;
  }
  .head {
    fill: var(--surface-2);
    stroke: var(--text-2);
    stroke-width: 1.5;
    stroke-linejoin: round;
  }
  .ear {
    fill: var(--text-2);
  }
  .side circle {
    fill: var(--lagoon);
  }
  .room circle {
    fill: var(--lagoon-soft);
    stroke: var(--lagoon);
    stroke-width: 1.5;
    stroke-dasharray: 2 3;
  }
  .centre {
    fill: var(--coral);
  }
  .centre.flat {
    fill: none;
    stroke: var(--coral);
    stroke-width: 2;
  }
  text {
    text-anchor: middle;
    font-size: 11px;
    fill: var(--text-2);
  }
  .in {
    fill: var(--accent-ink);
    font-weight: 600;
    font-size: 10px;
  }
</style>
