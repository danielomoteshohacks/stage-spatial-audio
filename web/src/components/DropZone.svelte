<script lang="ts">
  // Drop a file or choose one. Nothing is uploaded: the file is read and rendered in this browser.
  import { ACCEPT } from "../lib/audio";
  import Icon from "./Icon.svelte";

  let { disabled = false, compact = false, onfile }: { disabled?: boolean; compact?: boolean; onfile: (f: File) => void } = $props();
  let over = $state(false);
  let input: HTMLInputElement | undefined = $state();
</script>

<button
  type="button"
  class="drop"
  class:over
  class:compact
  {disabled}
  onclick={() => input?.click()}
  ondragover={(e) => {
    e.preventDefault();
    over = true;
  }}
  ondragleave={() => (over = false)}
  ondrop={(e) => {
    e.preventDefault();
    over = false;
    const f = e.dataTransfer?.files?.[0];
    if (f) onfile(f);
  }}
>
  <span class="ring" aria-hidden="true"><Icon name="upload" size={compact ? 18 : 24} /></span>
  <span class="text">
    <span class="title">{compact ? "Open another file" : "Drop a stereo file here"}</span>
    {#if !compact}<span class="faint">or choose one: WAV, FLAC, MP3, Ogg, Opus or M4A, up to 15 minutes. It stays on this device.</span>{/if}
  </span>
</button>
<!-- hidden, not visually hidden: the button above is the control, so this stays out of the tab order and the accessibility tree. -->
<input bind:this={input} hidden type="file" accept={[...ACCEPT, "audio/*"].join(",")}
  onchange={(e) => {
    const el = e.currentTarget as HTMLInputElement;
    const f = el.files?.[0];
    el.value = "";
    if (f) onfile(f);
  }} />

<style>
  .drop {
    width: 100%;
    display: flex;
    align-items: center;
    gap: var(--gap-4);
    padding: var(--gap-5);
    text-align: left;
    background: var(--surface-2);
    border: 1.5px dashed var(--hairline-strong);
    border-radius: var(--radius-md);
    transition: border-color var(--dur-2) var(--ease), background var(--dur-2) var(--ease);
  }
  .drop.compact {
    padding: var(--gap-2) var(--gap-4);
    border-style: solid;
    width: auto;
    border-radius: var(--radius-pill);
    background: var(--surface);
  }
  .drop.over,
  .drop:hover {
    border-color: var(--accent);
  }
  .drop.over {
    background: var(--accent-soft);
  }
  .ring {
    flex: none;
    width: 48px;
    height: 48px;
    border-radius: 50%;
    display: grid;
    place-items: center;
    background: var(--accent-soft);
    color: var(--accent);
  }
  .compact .ring {
    width: 32px;
    height: 32px;
  }
  .text {
    display: grid;
    gap: 2px;
  }
  .title {
    font-weight: 600;
  }
  .faint {
    font-size: var(--text-sm);
  }
</style>
