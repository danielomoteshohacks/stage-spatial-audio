# 0033. A tool, not a player: a C++ engine in WebAssembly, and nothing leaves the browser

- Status: accepted
- Date: 2026-12-16
- Supersedes: 0002 (for the browser); the web parts of 0028 and 0029

## Context

The web app was a streaming-style player over the Python server (0028, 0029). Every song went to a
Hugging Face Space that sleeps when idle, so a first visitor waited about 35 seconds before hearing
anything, and the page failed whenever the server or the network did: on 16 December 2026 the live
page tried to reach 127.0.0.1 and showed only errors (fixed in #16). A reviewer opening the link
once should see it work.

What SoundStage is for was also settled: a tool to upmix a stereo file to binaural for
headphones, and to test and measure what that does to a mix. It is not a music service.

Separately, the interaural delays in `hrtf-pack-v1` are wrong for most directions: taken from the
phase of the measured responses, they wrap round and disagree with the level differences, which
narrows the image of every render made with that pack.

## Decision

1. **The render runs in the browser**, in a worker, from a C++17 engine compiled to
   WebAssembly (`core/`). Freestanding: no C library, no exceptions, no runtime type information,
   so the module is 54 KB, has no imports, and is instantiated with no glue code. Each job gets a
   fresh instance, because WebAssembly memory cannot shrink and a long song would otherwise hold
   its peak memory for the life of the page; a new render ends the worker, the only way to stop a
   WebAssembly loop part way.
2. **One renderer, chosen for what it can promise without a listening test**: an STFT split of
   centre, sides and ambience (Avendano and Jot), measured head filters, and two passes that hold
   width, tone and loudness to the original. No separation network: it would need a server or a
   large download, and its errors are audible. The object renderer stays in the Python pipeline.
3. **The engine measures as well as renders**, with the same code for the original and the render,
   so the comparison on the page is like for like.
4. **The head filter table is rebuilt** from the SADIE II BRIRs: minimum-phase filters with the
   interaural delay fitted to the measured onsets by a spherical-head model (Woodworth; fitted head
   radius 9.3 cm), applied as a separate pure delay.
5. **C++, not Rust** (0002 chose Rust). The engine is small and self-contained; C++ with clang
   gives a smaller module with no runtime and no build dependencies beyond LLVM, and the native
   build runs the same code under AddressSanitizer and UndefinedBehaviorSanitizer for the tests.
   The memory-safety argument for Rust is answered here by the sanitizer runs, one bump allocator
   that frees everything at once, and the sandbox: the module cannot touch anything outside its
   own memory.
6. **The web app is only the tool.** The catalogue, calibration game, blind test and stems
   screens are removed from it. The Python package, the server and their decisions stay.

## Consequences

- The link works with no server: first sound in a few seconds, offline after one visit, nothing
  uploaded, no running cost.
- Files up to 15 minutes at 48 kHz; longer ones are refused with a message, because the page then
  holds several copies of the audio.
- The browser's decoder resamples compressed files to the audio device's rate; WAV is read
  directly at its own rate. The page says which happened.
- The server's renders still use `hrtf-pack-v1` until the pack is rebuilt with fitted delays.
- What the page cannot show is whether people prefer the render; that still needs listeners.

## Alternatives considered

- Keep the server and fix its availability: a paid always-on machine, and the upload wait remains.
- Port the Python object renderer to WebAssembly: it depends on separation, so the download or the
  server returns.
- Web Audio's `PannerNode` with its built-in HRTF: one fixed, unmeasured head, no control over
  delays, and no offline render to export or measure.
- Rust (0002): equally fast; a larger toolchain and module for this size of engine.
