# SoundStage

**Render a stereo mix to binaural for headphones, in the browser, and measure exactly what changed.**

[![CI](https://github.com/danielomoteshohacks/stage-spatial-audio/actions/workflows/ci.yml/badge.svg)](https://github.com/danielomoteshohacks/stage-spatial-audio/actions/workflows/ci.yml)
[![Licence](https://img.shields.io/badge/licence-Apache--2.0-blue.svg)](LICENSE)
![Engine](https://img.shields.io/badge/engine-C%2B%2B17%20to%20WebAssembly%2C%2058%20KB-1FC8B4.svg)

**Open it:** <https://soundstage-phi.vercel.app> (with headphones on)

![SoundStage on a desktop](docs/screens/workbench-desktop-light.png)

SoundStage takes a stereo file, places it on a virtual stage in front of a measured human head,
and gives back a binaural file for headphones, with a side-by-side measurement of the original
and the render. It does two jobs:

- **Upmixing:** turn a stereo master into a headphone version that sits in front of you instead
  of inside your head, without changing its loudness, its tone or its centre.
- **Testing:** hear and measure what a binaural render does to a mix: loudness, true peak,
  correlation, mono compatibility, interaural cross-correlation, and level, level difference and
  coherence in 30 frequency bands, for the original and the render side by side.

Everything runs on your machine. The audio never leaves the browser, there is no account and no
server, and the page works offline after the first visit.

## Using it

1. Drop a file on the page (WAV at any rate from 8 to 384 kHz, 8 to 32-bit or float; FLAC, MP3,
   Ogg, Opus or AAC through the browser's decoder), or pick a test signal.
2. Press play. **A** is the original and **B** the render. They switch sample-locked and at the
   same loudness, so the comparison is fair.
3. Adjust the stage width, the room, and how the centre is treated. The render follows after a
   short pause.
4. Read the measurements, then export a 24-bit WAV (with TPDF dither), a 32-bit float WAV, or the
   full report as JSON.

Keyboard: Space plays and pauses, A and B choose the version, T toggles between them, and the
arrow keys move 5 seconds.

The **test signals** are generated in the page and are the same every time, so renders can be
compared across settings and versions: a pan walk (hard left to hard right, then out-of-phase and
uncorrelated bursts), pink noise in the centre, and a short demo mix with known positions.

## How the render works

```mermaid
flowchart LR
    A[Stereo in] --> B[Bass below the crossover<br/>passes through, zero phase]
    A --> C[STFT 2048, hop 512]
    C --> D[Centre, sides and ambience<br/>by inter-channel similarity]
    D --> E[Sides at plus and minus the stage angle<br/>ambience wide and behind]
    E --> F[Minimum-phase KU100 head filters<br/>plus the far ear's delay]
    F --> G[Width and timbre matched<br/>in third-octave bands]
    G --> H[Loudness matched, BS.1770<br/>true-peak limited]
    B --> H
    H --> I[Binaural out]
```

- **Split.** Each time-frequency cell is divided between centre, sides and ambience by how alike
  the two channels are there (after Avendano and Jot, 2004). No neural network is involved, so
  there are no separation artefacts and no model to download.
- **The centre stays as mixed** by default: the vocal, kick and bass are not filtered, so a mix
  that works in mono keeps working in mono. "Placed in front" sends the centre through the head
  filters at 0 degrees instead.
- **Heads.** Measured filters from the SADIE II database (Neumann KU100, University of York),
  converted to minimum phase with the interaural delay put back as a pure delay. The delay is
  fitted to the measured onsets with a spherical-head model (radius 9.3 cm), which removes the
  phase wrapping that makes many HRTF sets sound narrow.
- **Neutral by construction.** Two passes. The first renders and measures; the second corrects
  the width (side-to-mid level per band, so the render is never narrower than the record) and the
  tone (the render's level per band matched to the original's). The integrated loudness is then
  matched to the original within 0.5 LU, and a look-ahead limiter keeps the true peak under the
  ceiling (-1 dBTP by default).

The engine is about 1,500 lines of dependency-free C++17 in [`core/`](core/), compiled with clang
to a 58 KB WebAssembly module (19 KB gzipped) that needs no imports and no JavaScript glue. It
runs in a worker, so the page stays responsive while it works. A four-minute song renders in about
6 seconds under Node (40 times real time) and uses under 200 MB.

## What it measures

| Measure | Definition |
|---|---|
| Integrated, momentary max and short-term max loudness (LUFS) | ITU-R BS.1770-4, EBU Tech 3341 |
| Loudness range (LU) | EBU Tech 3342 |
| True peak (dBTP) | BS.1770-4 annex 2, 4x oversampling (2x at 96 kHz and above) |
| Sample peak, RMS and DC per channel | |
| Correlation | Pearson, -1 to +1 |
| Side to mid (dB) | How wide the signal is |
| Mono loss (LU) | Loudness lost when the two channels are summed, or "cancels" |
| IACC and its lag | Largest normalised interaural cross-correlation within 1 ms either way |
| Time-difference spread and histogram | Short-term (93 ms frames) cross-correlation peak, 200 Hz to 1.6 kHz, within 1 ms, weighted by frame energy. A mix panned only by level reads 0; the render's head delays show up here, where the whole-song measures above stay close to the record by design |
| Per band (30 third-octaves) | Left, right, mid and side level, level difference, coherence |

The head filter at the current stage angle is drawn as well, so you can see what each ear receives.

![The measurement charts for the demo, original and render](docs/screens/workbench-charts-dark.png)

The demo groove above: the render keeps the record's level, width and coherence band by band, while
the time differences spread out as sources off to the side reach the far ear later.

## Tests

| Suite | What it checks |
|---|---|
| `core/test.sh`: 109 native checks under ASan and UBSan | Maths approximations; FFT against a direct transform and round trip; loudness of reference sines and the Tech 3342 range case; true peak of an inter-sample peak; the limiter's ceiling; the head filters' delays against the model, level differences and left-right symmetry; the bass bypass; a mono record rendered unchanged; placement by level and by time; loudness, true peak and width after rendering; silence, DC, one sample, full-scale squares, out-of-range settings; the analysis on known signals (polarity, delay, fractional delay, band levels, short-term time differences at 8 to 192 kHz, every band measured at 8 to 96 kHz); speed |
| `core/tests/wasm_check.mjs` | The built module loads with no imports, places a source, and how fast it runs |
| `web`: vitest, 40 tests | The shipped WebAssembly module end to end at 44.1, 48 and 96 kHz; WAV reading (8 to 32-bit, float, EXTENSIBLE, cut short) and writing; fold-down from mono and 5.1; the test signals; that a level-panned walk gains time differences after the render |
| `web/e2e/workbench.mjs` in Chrome, 57 checks | The built page on desktop and phone: first visit in both themes; fifteen kinds of input (16, 24-bit and float WAV at 22 to 96 kHz, mono, 5.1, a float file 4 dB over full scale, silence, one sample, MP3, FLAC, Ogg, AAC, Opus) and three damaged ones; exports checked byte by byte; rapid control changes; 10 and 15 minute files (about 27x real time on a CI runner); a phone with a 4x slower CPU on slow 4G; offline; keyboard only; the theme (light by default with no flash of dark, the toggle, a kept choice) |
| Lighthouse (mobile, both themes) | Performance and accessibility at least 0.9; the last run scored 0.98 and 1.00 |

Not yet done: a controlled listening test. The measurements show the render keeps the loudness,
the tone and the centre and places the sides where they are meant to be; whether people prefer it
to plain stereo on headphones is for listeners to say.

## Build it

Web (Node 20 or later):

```bash
cd web
npm ci
npm run dev        # http://localhost:5173
npm test           # unit tests, including the WebAssembly engine
npm run build && node e2e/workbench.mjs   # browser tests (needs the playwright package)
```

Engine (clang and wasm-ld from LLVM 15 or later; any C++17 compiler for the tests):

```bash
./core/test.sh                    # native unit tests with sanitizers
./core/build.sh                   # writes web/src/lib/core/soundstage.wasm
node core/tests/wasm_check.mjs    # checks the module under Node
```

The head filter table (`web/src/lib/core/ku100-horizontal.bin`) is built from the SADIE II
impulse responses by [`core/tools/make_hrtf_asset.py`](core/tools/make_hrtf_asset.py).

## Repository layout

| Path | What it is |
|---|---|
| [`core/`](core/) | The C++ engine (render, analysis, loudness, FFT, head filters), its tests and the WebAssembly build |
| [`web/`](web/) | The web tool (Svelte 5, TypeScript, Vite); the engine runs in a worker |
| [`docs/decisions/`](docs/decisions/) | Why each major choice was made; 0033 covers the engine |
| [`src/stage/`](src/stage/), [`space/`](space/), [`training/`](training/) | The research pipeline in Python ([`docs/research-pipeline.md`](docs/research-pipeline.md)) |
| [`tools/`](tools/), [`configs/`](configs/), [`schemas/`](schemas/), [`tests/`](tests/) | Supporting the Python pipeline |
| [`experiments/`](experiments/), [`benchmarks/`](benchmarks/) | Hypotheses with their pass conditions, and reproducible measurements |

## The research pipeline

Alongside the tool is a Python package that goes further: it separates a song into parts and
renders each as an object at its own direction, with a fidelity guard that compares every render
with the original. It needs a server and is slower. Its status, benchmarks and known issues are in
[`docs/research-pipeline.md`](docs/research-pipeline.md).

```bash
python -m pip install -e ".[dev]"
ruff check . && pytest -q
```

## Credits and references

- Head filters: SADIE II Database, subject D1 (Neumann KU100), The Audio Lab, University of York.
  C. Armstrong, L. Thresh, D. Murphy and G. Kearney, "A Perceptual Evaluation of Individual and
  Non-Individual HRTFs: A Case Study of the SADIE II Database", Applied Sciences 8(11), 2029,
  2018. Copyright 2018 University of York, Apache License 2.0.
- C. Avendano and J.-M. Jot, "A frequency-domain approach to multichannel upmix", Journal of the
  Audio Engineering Society 52(7/8), 2004.
- ITU-R BS.1770-4 (loudness and true peak); EBU Tech 3341 and Tech 3342.
- R. S. Woodworth and H. Schlosberg, Experimental Psychology, 1954 (the spherical-head delay model).

Every model and dataset used by the Python pipeline is listed with its licence in
[`models/MANIFEST.md`](models/MANIFEST.md). No audio, models or datasets are committed.

SoundStage is an independent project, not affiliated with or endorsed by Apple, Dolby or any
streaming service.

## Licence

Code is licensed under [Apache-2.0](LICENSE). The head filter data keeps its own licence (Apache
2.0, University of York).
