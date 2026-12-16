# web

The SoundStage tool in the browser: choose a stereo file or a test signal, hear the original and
the binaural render switched sample-locked, adjust the render, compare the measurements, export.
Svelte 5, TypeScript and Vite. The render and the measurements come from the C++ engine in
[`../core`](../core), compiled to WebAssembly and run in a worker; nothing is uploaded and there is
no server. Decision [0033](../docs/decisions/0033-in-browser-engine.md) explains why.

## Develop

```bash
npm ci
npm run dev        # http://localhost:5173
```

The compiled engine (`src/lib/core/soundstage.wasm`) and the head filter table
(`src/lib/core/ku100-horizontal.bin`) are committed, so the page builds without LLVM. After
changing anything in `core/`, run `../core/build.sh`.

## Check

```bash
npm run check      # svelte-check, warnings fail
npm run lint
npm test           # vitest: the WebAssembly engine end to end, WAV, fold-down, signals
npm run build
npm run size       # first load at most 250 KB gzipped, fonts included
node e2e/workbench.mjs          # Chromium, desktop and phone (needs the playwright package)
CHROME_PATH=/path/to/chrome npm run lighthouse
```

## Layout

| Path | What it is |
|---|---|
| `src/App.svelte` | The page: input, listen, measurements, render controls |
| `src/lib/core/` | The engine wrapper (`core.ts`), the worker and its client, settings, analysis parsing |
| `src/lib/wav.ts` | WAV reader (PCM 8 to 32-bit, float 32 and 64, EXTENSIBLE, RF64) and writer (24-bit with TPDF dither, float) |
| `src/lib/audio.ts` | Reading a file: WAV directly, anything else through the browser's decoder; fold-down to stereo |
| `src/lib/signals.ts` | The generated test signals |
| `src/lib/engine.ts` | Sample-locked A/B playback |
| `src/components/` | Waveform, stage diagram, band charts, controls, measurement tables |
| `public/sw.js` | Service worker: the page and the engine work offline after one visit |

The colours and type are described in [`BRAND.md`](BRAND.md).
