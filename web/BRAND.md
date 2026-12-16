# SoundStage look (v4, the workbench)

SoundStage is a tool you keep open next to a mix: quiet surfaces, numbers that line up, and two
colours that always mean the same thing. Light is the default; dark follows the system setting
unless the person chooses with the toggle in the header. Every value lives in
`src/styles/tokens.css`; this page says why.

## Colour

| Token | Light | Dark | Use |
|---|---|---|---|
| `--bg` | #f3f4f8 | #0e0f1d | Page. Cool off-white; a deep blue-black rather than black, so shadows still read |
| `--surface` | #ffffff | #171a2f | Cards |
| `--surface-2` | #f5f6fa | #1e2139 | Wells inside cards: the drop zone, the charts |
| `--text` | #14162b | #f1f2f8 | Body text and numbers |
| `--text-2` | #4b4f66 | #b3b6cc | Secondary text |
| `--text-3` | #5f6378 | #9599b2 | Captions, hints and units, never body copy |
| `--lagoon` | #07756a | #34d6c2 | The spatial render, the primary action, focus |
| `--coral` | #c4432a | #ff8a6d | The original, and warnings |
| `--review` | #8a5a00 | #f2c14e | Notes about the input (clipped, silent, folded down) |

Lagoon means "spatial" and coral means "original" everywhere: the A/B switch, the waveform, the
measurement columns and the chart lines. Learn it once and every chart reads without its legend.

Contrast, WCAG 2.1 relative luminance, computed from the hex values above:

| Pair | Light | Dark |
|---|---|---|
| text on bg | 16.2 | 17.0 |
| text-2 on surface | 8.0 | 8.6 |
| text-3 on surface / surface-2 | 5.9 / 5.5 | 6.1 / 5.6 |
| lagoon on surface / surface-2 | 5.6 / 5.2 | 9.4 / 8.7 |
| label on a lagoon button | 5.6 (white) | 9.3 (dark ink) |
| coral on surface | 5.0 | 7.4 |
| review on surface | 5.9 | 10.2 |

Text never goes below 4.5:1.

## Surfaces

Cards on the page, wells inside cards, a hairline between rows. Elevation is three layered shadows
(`--shadow-1..3`), each a tight contact shadow plus one or two wide soft ones, never a single blur.
A very fine grain (`--grain-opacity`) keeps large flat areas from banding. The play button is the
one object with a coloured shadow, which makes it the obvious thing to press.

## Type

Instrument Sans for the interface and Bricolage Grotesque (700) for the headline, both SIL OFL.
The measurement table uses tabular figures so columns hold still as values change. Sizes are a
fixed scale (`--text-xs` to `--text-hero`); the hero size is `clamp`ed so a 360 px phone never
wraps the title.

## Layout

One page. On a phone the cards stack in reading order: input, listen, measurements, then the
render controls. From 960 px the controls move to a 340 px column beside the rest and stay in view
while the numbers update. Hit areas are at least 44 px.

## Motion

Short and functional: 120, 240 and 420 ms with one ease and two springs sampled as CSS `linear()`.
Under `prefers-reduced-motion` every duration is 0 and the springs are linear.
