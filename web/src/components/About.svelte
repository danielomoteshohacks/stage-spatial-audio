<script lang="ts">
  // How it works, what it measures, its limits and its sources. Plain prose on purpose: a reviewer
  // should be able to check every claim here against the code and the references.
</script>

<div class="about">
  <section>
    <h3>What it does</h3>
    <p>
      SoundStage turns a stereo mix into a binaural one for headphones. A stereo mix played on headphones sits in a line
      between the ears; played on loudspeakers it sits in front of you. The render puts the mix back in front and gives the
      room around it somewhere to go, while the vocal, the bass and the overall tone stay as the record has them.
    </p>
  </section>

  <section>
    <h3>How the render works</h3>
    <ol>
      <li><strong>Split.</strong> A short-time Fourier transform (2048-point frames, 75% overlap) finds, in every frequency bin, how much of the sound is shared by both channels (the centre), how much is panned (the sides) and how much is uncorrelated (the room), following Avendano and Jot's upmix.</li>
      <li><strong>Bass.</strong> Below the crossover the signal bypasses all of this, unchanged, through a zero-phase split, because low bass carries almost no direction.</li>
      <li><strong>Place.</strong> The sides go through head-related transfer functions (HRTFs) at the stage angle and the room at the room angle, using the SADIE II KU100 measurements rebuilt as minimum-phase filters with a fitted interaural delay. The centre stays as mixed, or is placed in front.</li>
      <li><strong>Correct.</strong> A first pass measures the record in third-octave bands; the second lifts or trims the sides band by band so the render keeps the record's width, and undoes the filters' colour.</li>
      <li><strong>Deliver.</strong> The result is matched to the record's integrated loudness (ITU-R BS.1770-4) and a look-ahead limiter keeps the true peak under the ceiling.</li>
    </ol>
    <p>
      The engine is about 1,500 lines of dependency-free C++ compiled to a 58 KB WebAssembly module. It runs in a background
      thread, renders a four-minute song in a few seconds and is checked by 105 unit tests, including the EBU loudness test
      signals and comparisons against a spherical-head model.
    </p>
  </section>

  <section>
    <h3>What the measurements mean</h3>
    <ul>
      <li><strong>Interaural correlation (IACC)</strong> is the peak cross-correlation of the two ears within ±1 ms. A stereo mix on headphones scores high; a real room scores lower. The render keeps it close to the record on purpose, so the width you mixed stays the width you hear.</li>
      <li><strong>Time-difference spread</strong> is what the head adds. Each short frame is cross-correlated between 200 Hz and 1.6 kHz and the delay at the peak is kept. A mix panned only by level has no delay between its channels and reads 0 µs; after the render, sounds off to one side reach the far ear later, up to about 0.7 ms, and the chart shows where they landed.</li>
      <li><strong>Level difference</strong> per band is the head shadow: a source on the left reaches the left ear louder, more so at high frequencies.</li>
      <li><strong>Coherence</strong> per band is how alike the two channels are, 1 meaning identical. Ambience lowers it.</li>
      <li><strong>Mono fold-down loss</strong> shows what summing to one channel costs, so a render that would collapse on a phone speaker is easy to spot.</li>
    </ul>
  </section>

  <section>
    <h3>Limits</h3>
    <ul>
      <li>Binaural audio needs headphones. On loudspeakers the render is not meant to be heard.</li>
      <li>The head filters are one measured head (a Neumann KU100). Everyone's ears differ, so how far forward and how far out of the head the sound appears varies from listener to listener.</li>
      <li>The engine places what the mix already pans. It does not separate instruments, so two sources panned to the same place move together.</li>
      <li>Files are read in full into memory. Very long files (over 15 minutes at 48 kHz) are refused rather than risk the browser running out of memory.</li>
    </ul>
  </section>

  <section>
    <h3>Privacy</h3>
    <p>Audio never leaves this device. Decoding, rendering, measuring and exporting all happen in the browser, and the page works offline once it has loaded.</p>
  </section>

  <section>
    <h3>Keyboard</h3>
    <dl class="keys">
      <div><dt><kbd>Space</kbd></dt><dd>Play or pause</dd></div>
      <div><dt><kbd>A</kbd> / <kbd>B</kbd></dt><dd>Original / spatial</dd></div>
      <div><dt><kbd>T</kbd></dt><dd>Switch between them</dd></div>
      <div><dt><kbd>←</kbd> <kbd>→</kbd></dt><dd>Back or forward 5 seconds</dd></div>
    </dl>
  </section>

  <section>
    <h3>Sources and credits</h3>
    <ul class="refs">
      <li>Head filters: SADIE II database, University of York, Apache License 2.0. C. Armstrong, L. Thresh, D. Murphy and G. Kearney, "A perceptual evaluation of individual and non-individual HRTFs: a case study of the SADIE II database," <em>Applied Sciences</em> 8(11), 2029, 2018.</li>
      <li>Upmix: C. Avendano and J.-M. Jot, "A frequency-domain approach to multichannel upmix," <em>Journal of the Audio Engineering Society</em> 52(7/8), 740–749, 2004.</li>
      <li>Loudness and true peak: ITU-R BS.1770-4; EBU Tech 3341 and 3342.</li>
      <li>Interaural delay: R. S. Woodworth's spherical-head model, fitted to the KU100 measurements (radius 9.3 cm).</li>
    </ul>
    <p>
      Source code, the Python reference implementation and the test suite:
      <a href="https://github.com/danielomoteshohacks/stage-spatial-audio" rel="noopener">github.com/danielomoteshohacks/stage-spatial-audio</a>.
    </p>
  </section>
</div>

<style>
  .about {
    display: grid;
    gap: var(--gap-5);
    font-size: var(--text-sm);
    color: var(--text-2);
    line-height: 1.6;
  }
  h3 {
    font-size: var(--text-md);
    color: var(--text);
    margin-bottom: var(--gap-2);
    letter-spacing: -0.01em;
  }
  ol,
  ul {
    margin: 0;
    padding-left: 1.2em;
    display: grid;
    gap: var(--gap-2);
  }
  ol + p {
    margin-top: var(--gap-3);
  }
  strong {
    color: var(--text);
  }
  .keys {
    display: grid;
    grid-template-columns: repeat(auto-fit, minmax(180px, 1fr));
    gap: var(--gap-2);
    margin: 0;
  }
  .keys div {
    display: flex;
    gap: var(--gap-2);
    align-items: center;
  }
  dt {
    min-width: 64px;
  }
  dd {
    margin: 0;
  }
  kbd {
    font-family: inherit;
    font-size: var(--text-xs);
    font-weight: 600;
    padding: 2px 6px;
    border: 1px solid var(--hairline-strong);
    border-bottom-width: 2px;
    border-radius: 6px;
    background: var(--surface);
    color: var(--text);
  }
  .refs {
    font-size: var(--text-xs);
  }
</style>
