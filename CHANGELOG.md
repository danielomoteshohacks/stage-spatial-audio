# Changelog

All notable changes are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/).

## [Unreleased]

### Changed
- SoundStage is now an in-browser tool for rendering stereo to binaural and measuring the result
  (decision 0033). The web page runs a C++ engine compiled to WebAssembly in a worker: no server,
  no upload, offline after one visit. Exports 24-bit and float WAV and a JSON report.
- The head filter table for the browser has its interaural delays fitted to the measured onsets;
  the delays in `hrtf-pack-v1` are wrong for most directions (still used by the Python server).
- The streaming catalogue, calibration game, blind test and stems screens are removed from the
  web app. The Python pipeline is documented in `docs/research-pipeline.md`.
- `stage-core/` (a placeholder for a Rust core) is replaced by `core/`.

### Added
- A short-term interaural time difference measure (spread and histogram, 200 Hz to 1.6 kHz). The
  whole-song measures stay close to the record by design; this one shows the head's delays.

### Fixed
- The A, B, T and arrow shortcuts did nothing while focus sat on a button, which is where it
  is right after clicking Play; they now work there, and Space and Enter still press the button.
- The live page tried to reach a server at 127.0.0.1 (#16).
- Third-octave bands below about 40 Hz could hold no FFT bin and read as silent; bins now count
  by their overlap with each band.
- A visitor with a dark system briefly saw the dark theme before the page settled on light, and
  the theme button could offer the theme already on screen.

### Added
- Repository structure, documentation, decision records, JSON schemas, tests and CI.
- Lite renderer (`stage.render.render_stereo`) and `scripts/render_clip.py` for headphone A/B clips.
- The project is called SoundStage (the Python package stays `stage`). Decision 0009.
- Fidelity report for every render (`report.json`, decision 0011): BS.1770-4 loudness, true peak,
  downmix, mono sum, low end, timestamped artifact flags and a verdict with reasons; thresholds in
  `configs/thresholds/guard.json`. PR #9's checks and decision (now 0010) are on main.
- `start="auto"`: the excerpt starts at the loudest window of the track by default.
- v2 engine, Phase 1: measured SADIE II KU100 HRTF pack built on GitHub Actions
  (`tools/hrtf-pack`), spherical interpolation, six binaural spaces (`configs/spaces`), zero-phase
  bass bypass, timbre and loudness matching. `space:<name>` profiles; `space:studio` is the
  default. Decisions 0012 to 0014.
- SoundStage Separator (decision 0015): our band-split, dual-domain network with a spatial
  front end and a Wiener and consistency back end (`stage.separation.ssep`), ONNX inference on
  the CPU, Kaggle training (`training/`), `scripts/eval_separation.py`, and the fallback chain
  ssep, teacher, Lite recorded in run.json.
- `stage.pipeline.run` with a per-stage run report (`schemas/run.schema.json`), Lite fallback and
  24-bit FLAC outputs; `scripts/process_track.py`.
- `stage.separation.demucs_sep` (optional `separation` extra: torch, demucs).
- `stage.guard.levels`, shared by `render_clip.py` and `make_abx.py`.
- `stage.service` and the Gradio backend in `space/`, with a Space deploy workflow.
- The web listening bench in `web/`.
