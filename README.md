<div align="center">

<a href="https://soundstage-phi.vercel.app"><img src="docs/readme/banner.webp" alt="SoundStage: renders a stereo mix to binaural for headphones, in the browser, and measures exactly what changed" width="100%"></a>

<br>

[![Open SoundStage](https://img.shields.io/badge/open-SoundStage-07756a?style=for-the-badge&labelColor=0e0f1d)](https://soundstage-phi.vercel.app)
[![CI](https://img.shields.io/github/actions/workflow/status/danielomoteshohacks/stage-spatial-audio/ci.yml?branch=main&style=for-the-badge&label=CI&labelColor=0e0f1d)](https://github.com/danielomoteshohacks/stage-spatial-audio/actions/workflows/ci.yml)
[![Licence](https://img.shields.io/badge/licence-Apache--2.0-c4432a?style=for-the-badge&labelColor=0e0f1d)](LICENSE)

![C++17](https://img.shields.io/badge/C%2B%2B17-to%20WebAssembly-34d6c2?style=flat-square&labelColor=171a2f)
![Engine](https://img.shields.io/badge/engine-58%20KB%2C%2019%20KB%20gzipped-34d6c2?style=flat-square&labelColor=171a2f)
![Svelte 5](https://img.shields.io/badge/Svelte%205-TypeScript-ff8a6d?style=flat-square&labelColor=171a2f)
![Tests](https://img.shields.io/badge/tests-109%20native%20%C2%B7%2040%20unit%20%C2%B7%2057%20browser-f2c14e?style=flat-square&labelColor=171a2f)
![Lighthouse](https://img.shields.io/badge/Lighthouse-98%20%C2%B7%20100-f2c14e?style=flat-square&labelColor=171a2f)

**[Open it](https://soundstage-phi.vercel.app)** · [Using it](#using-it) · [How the render works](#how-the-render-works) · [What it measures](#what-it-measures) · [Tests](#tests) · [Build it](#build-it) · [References](#credits-and-references)

</div>

<br>

SoundStage takes a stereo file, places it on a virtual stage in front of a measured human head, and gives back a binaural file for headphones, with a side-by-side measurement of the original and the render. It does two jobs:

- **Upmixing:** turn a stereo master into a headphone version that sits in front of you instead of inside your head, without changing its loudness, its tone or its centre.
- **Testing:** hear and measure what a binaural render does to a mix: loudness, true peak, correlation, mono compatibility, interaural cross-correlation, and level, level difference and coherence in 30 frequency bands, for the original and the render side by side.

> [!TIP]
> Put headphones on before you press play. Binaural audio is made for two ears with nothing in between, so speakers will not give the effect.

<table>
<tr>
<td width="50%" valign="top">

**Everything runs on your machine**

The audio never leaves the browser. There is no account, no upload and no server, and the page works offline after the first visit. The engine is about 1,500 lines of dependency-free C++17, compiled to a 58 KB WebAssembly module that runs in a worker.

</td>
<td width="50%" valign="top">

**Neutral by construction**

The render keeps the record's integrated loudness within 0.5 LU, its tone band by band, and its centre as mixed. It is never narrower than the record, and its true peak stays under the ceiling, -1 dBTP by default.

</td>
</tr>
</table>

<p align="center">
  <img src="docs/screens/workbench-desktop-light.png" alt="The SoundStage workbench on a desktop, with the player, the controls and the measurements" width="92%">
</p>

## Using it

1. Drop a file on the page, or pick a test signal. WAV at any rate from 8 to 384 kHz, 8 to 32-bit or float, is read directly; FLAC, MP3, Ogg, Opus and AAC go through the browser's decoder. Files can run up to 15 minutes at 48 kHz.
2. Press play. **A** is the original and **B** the render. They switch sample-locked and at the same loudness, so the comparison is fair.
3. Adjust the stage width, the room, and how the centre is treated. The render follows after a short pause.
4. Read the measurements, then export a 24-bit WAV (with TPDF dither), a 32-bit float WAV, or the full report as JSON.

<table>
<tr>
<th align="left">Keyboard</th>
<th align="left">Test signals</th>
</tr>
<tr>
<td valign="top">

| Key | Does |
|---|---|
| <kbd>Space</kbd> | Play and pause |
| <kbd>A</kbd> / <kbd>B</kbd> | Original / render |
| <kbd>T</kbd> | Toggle between them |
| <kbd>←</kbd> <kbd>→</kbd> | Move 5 seconds |

</td>
<td valign="top">

Generated in the page and the same every time, so renders can be compared across settings and versions:

- **Pan walk:** hard left to hard right, then out-of-phase and uncorrelated bursts
- **Pink noise** in the centre
- **Demo mix:** a short groove with known positions

</td>
</tr>
</table>

## How the render works

<p align="center">
  <img src="docs/readme/stage.webp" alt="A top-down view of the stage: the centre straight ahead, the sides at plus and minus 30 degrees, the ambience at plus and minus 110 degrees, and the bass passing through untouched" width="100%">
</p>

Each time-frequency cell of the record is divided between centre, sides and ambience by how alike the two channels are there, after Avendano and Jot (2004). No neural network is involved, so there are no separation artefacts and no model to download. The centre stays as mixed by default, so the vocal, kick and bass are not filtered and a mix that works in mono keeps working in mono. "Placed in front" sends the centre through the head filters at 0° instead.

<p align="center">
  <img src="docs/readme/render.webp" alt="The six steps of the render: bass bypass, centre and sides, ambience, placement, width and tone, loudness and peaks, in two passes" width="100%">
</p>

#### The maths

Every frame is a 2048-point short-time Fourier transform with a hop of 512 and a square-root Hann window. Below the crossover $f_c$ (120 Hz by default) the record passes through, split off by a zero-phase pair of weights that sum to exactly one, so nothing is lost at the crossover:

```math
w_{\text{low}}(f) = \frac{1}{1 + (f/f_c)^{8}}, \qquad w_{\text{high}}(f) = 1 - w_{\text{low}}(f)
```

With the auto and cross spectra $S_{LL}$, $S_{RR}$ and $S_{LR}$ smoothed over about 40 ms, the similarity $\psi$ is 1 for content panned to the middle and 0 for content in one channel. The centre and the two sides follow from it, and they sum back to the record exactly:

```math
\psi = \frac{2\,|S_{LR}|}{S_{LL} + S_{RR}}, \qquad C = \psi^{3}\,\frac{L + R}{2}, \qquad \text{side}_L = L - C, \quad \text{side}_R = R - C
```

The part of each side that is incoherent between the channels (reverb tails, room tone, wide pads) is the ambience. With the coherence $\varphi$ and the ambience setting $a$, the share moved round the head is:

```math
\varphi = \frac{|S_{LR}|}{\sqrt{S_{LL}\,S_{RR}}}, \qquad \text{share} = a\,(1 - \varphi)
```

The sides then go through measured head filters at plus and minus the stage angle, and the ambience at plus and minus the ambience angle. A stricter centre setting raises the exponent on $\psi$ from 3 up to 8, sending more to the sides.

#### Two passes

The first pass renders and measures, per third-octave band $b$, the side-to-mid energy and the total energy of the record and of the render. The second pass renders again with two smooth static corrections. The side signal is lifted or cut so the render is never narrower than the record, then each band's level is set to the record's:

```math
g_{\text{width}}[b] = \frac{S_o[b]\,/\,M_o[b]}{S_r[b]\,/\,M_r[b]} \;\; (\text{-6 to +9 dB}), \qquad g_{\text{tone}}[b] = \frac{E_o[b]}{E_r[b]} \;\; (\pm 6\text{ dB})
```

where $o$ is the original, $r$ the render, $M$ and $S$ the mid and side energy and $E$ the total. Finally the render is scaled to the record's integrated loudness (ITU-R BS.1770-4), and a transparent zero-phase limiter keeps its true peak under the ceiling. The gain at each sample is the minimum of what it needs over 40 ms, averaged over 40 ms, and the same in both channels so the image does not move.

### The head

<p align="center">
  <img src="docs/readme/head-filters.webp" alt="Two charts from the shipped head filter table: the time difference between the ears against azimuth, 278 microseconds at 30 degrees and 698 at 90; and the level at each ear for a source at 30 degrees left" width="100%">
</p>

The head filters are measured: the SADIE II database, Neumann KU100 dummy head, University of York. They are converted to minimum phase, and the interaural delay is put back as a pure delay. That delay comes from a spherical head whose radius is fitted to the onsets of the measured KU100 responses:

```math
\tau(\theta) = \frac{a}{c}\,\left(\theta + \sin\theta\right), \qquad a = 9.3\text{ cm}, \quad c = 343\text{ m/s}
```

for the lateral angle $\theta$. The fit matches every measured direction within 25 µs, below what a listener can tell apart, and it removes the phase wrapping that makes many HRTF sets sound narrow. The table the page ships holds the horizontal plane every 2°, in 93 KB.

<details>
<summary><b>Why the delay is fitted and not taken from the measurements</b></summary>

<br>

The delays in the original pack were found by an onset threshold on head responses low-passed at 3 kHz. The SADIE II responses are close to linear phase, so the low-pass ringing ahead of each onset crosses the threshold early and the result wraps. At 30° left the pack gives -424 µs, the right ear first, while the level difference of 10.8 dB puts the source plainly on the left. The spherical-head fit has none of that problem. The table is built by [`core/tools/make_hrtf_asset.py`](core/tools/make_hrtf_asset.py).

</details>

### Speed

A four-minute song renders in about 6 seconds under Node, 40 times real time, using under 200 MB. The 10 and 15 minute browser tests run at about 27 times real time on a CI runner. The engine needs no imports and no JavaScript glue, and it runs in a worker, so the page stays responsive while it works.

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
| Time-difference spread and histogram | Short-term (93 ms frames) cross-correlation peak, 200 Hz to 1.6 kHz, within 1 ms, weighted by frame energy |
| Per band (30 third-octaves) | Left, right, mid and side level, level difference, coherence |

The head filter at the current stage angle is drawn as well, so you can see what each ear receives.

<p align="center">
  <img src="docs/screens/workbench-charts-dark.png" alt="The measurement charts for the demo, original and render" width="80%">
</p>

The demo groove above: the render keeps the record's level, width and coherence band by band, while the time differences spread out as sources off to the side reach the far ear later. A mix panned only by level reads 0 on the time-difference measure. The render's head delays show up there, where the whole-song measures stay close to the record by design.

## Tests

```bash
./core/test.sh                    # 109 native checks under ASan and UBSan
node core/tests/wasm_check.mjs    # the built module under Node
cd web && npm test                # 40 unit tests, including the shipped WebAssembly engine
npm run build && node e2e/workbench.mjs   # 57 checks in Chrome (needs the playwright package)
```

| Suite | What it checks |
|---|---|
| `core/test.sh`<br>109 native checks | Maths approximations; FFT against a direct transform and round trip; loudness of reference sines and the Tech 3342 range case; true peak of an inter-sample peak; the limiter's ceiling; the head filters' delays against the model, level differences and left-right symmetry; the bass bypass; a mono record rendered unchanged; placement by level and by time; loudness, true peak and width after rendering; silence, DC, one sample, full-scale squares, out-of-range settings; the analysis on known signals (polarity, delay, fractional delay, band levels, short-term time differences at 8 to 192 kHz, every band measured at 8 to 96 kHz); speed |
| `core/tests/wasm_check.mjs` | The built module loads with no imports, places a source, and how fast it runs |
| `web` vitest<br>40 tests | The shipped WebAssembly module end to end at 44.1, 48 and 96 kHz; WAV reading (8 to 32-bit, float, EXTENSIBLE, cut short) and writing; fold-down from mono and 5.1; the test signals; that a level-panned walk gains time differences after the render |
| `web/e2e/workbench.mjs`<br>57 checks in Chrome | The built page on desktop and phone: first visit in both themes; fifteen kinds of input (16, 24-bit and float WAV at 22 to 96 kHz, mono, 5.1, a float file 4 dB over full scale, silence, one sample, MP3, FLAC, Ogg, AAC, Opus) and three damaged ones; exports checked byte by byte; rapid control changes; 10 and 15 minute files; a phone with a 4x slower CPU on slow 4G; offline; keyboard only; the theme |
| Lighthouse<br>mobile, both themes | Performance and accessibility at least 0.9; the last run scored 0.98 and 1.00 |

CI runs every suite on each push and pull request, along with a fresh WebAssembly build checked against the committed module.

## Build it

Web (Node 20 or later):

```bash
cd web
npm ci
npm run dev        # http://localhost:5173
```

Engine (clang and wasm-ld from LLVM 15 or later; any C++17 compiler for the tests):

```bash
./core/build.sh    # writes web/src/lib/core/soundstage.wasm
```

## Repository layout

```text
stage-spatial-audio/
├── core/                 the C++ engine
│   ├── src/              render, analysis, loudness, FFT, head filters, the WebAssembly API
│   ├── tests/            native unit tests and the module check
│   └── tools/            builds the head filter table from SADIE II
├── web/                  the tool: Svelte 5, TypeScript, Vite; the engine runs in a worker
│   ├── src/lib/core/     the shipped module, the head filter table and the worker
│   └── e2e/              the browser tests
├── docs/
│   ├── decisions/        why each major choice was made; 0033 covers the engine
│   └── research-pipeline.md
├── src/stage/            the research pipeline in Python
├── space/, training/     its server and its separator training
├── tools/, configs/, schemas/, tests/     supporting the Python pipeline
└── experiments/, benchmarks/              hypotheses with pass conditions, reproducible measurements
```

## The research pipeline

Alongside the tool is a Python package that goes further: it separates a song into parts and renders each as an object at its own direction, with a fidelity guard that compares every render with the original. It needs a server and is slower. Its status, benchmarks and known issues are in [`docs/research-pipeline.md`](docs/research-pipeline.md).

```bash
python -m pip install -e ".[dev]"
ruff check . && pytest -q
```

## Limitations

- **No listening test yet.** The measurements show the render keeps the loudness, the tone and the centre and places the sides where they are meant to be. Whether people prefer it to plain stereo on headphones is for a controlled listening test to say.
- **One head.** The filters are a dummy head's, not the listener's own. Heads differ, so as with any non-individual set, front and back can blur for some listeners.
- **The horizontal plane only.** Sources are placed round the head, not above or below it.
- **Files up to 15 minutes at 48 kHz.** Longer ones are refused with a message, because the page then holds several copies of the audio in memory.

## Credits and references

1. C. Armstrong, L. Thresh, D. Murphy and G. Kearney, "A Perceptual Evaluation of Individual and Non-Individual HRTFs: A Case Study of the SADIE II Database", *Applied Sciences* 8(11), 2029, 2018. Head filters: SADIE II, subject D1 (Neumann KU100), The Audio Lab, University of York. Copyright 2018 University of York, Apache License 2.0.
2. C. Avendano and J.-M. Jot, "A frequency-domain approach to multichannel upmix", *Journal of the Audio Engineering Society* 52(7/8), 2004.
3. R. S. Woodworth and H. Schlosberg, *Experimental Psychology*, 1954 (the spherical-head delay model).
4. ITU-R BS.1770-4, *Algorithms to measure audio programme loudness and true-peak audio level*.
5. EBU Tech 3341 (loudness metering) and Tech 3342 (loudness range).

Every model and dataset used by the Python pipeline is listed with its licence in [`models/MANIFEST.md`](models/MANIFEST.md). No audio, models or datasets are committed.

SoundStage is an independent project, not affiliated with or endorsed by Apple, Dolby or any streaming service.

## Licence

Code is licensed under [Apache-2.0](LICENSE). The head filter data keeps its own licence (Apache 2.0, University of York).

<br>

<div align="center">

<sub>Built by <b>Daniel Olumide Omotesho</b></sub>

</div>
