"""Build the horizontal-plane head filter table the browser engine loads (web/public/hrtf).

Input: the measured SADIE II KU100 pack (release hrtf-pack-v1, sadie2-d1-ku100.npz), made by
src/stage/spatial/hrtfpack.py from the University of York's SOFA files: 4000 directions, each a
log magnitude per ear on 129 bins (256-point FFT at 48 kHz) and one interaural time difference,
already smoothed over the sphere.

The ITDs in that pack are not used. They were found by an onset threshold on HRIRs low-passed at
3 kHz, and the SADIE II HRIRs are close to linear phase (their SOFA comment says so), so the
low-pass ringing ahead of each onset crosses the threshold early and the result wraps: the pack
gives -424 us at 30 degrees left (the right ear first) while the level difference, 10.8 dB, puts
the source plainly on the left. Instead the ITD comes from a spherical head (Woodworth:
a/c * (theta + sin theta) for lateral angle theta) whose radius is fitted to the onsets of the
measured KU100 room responses in the same release (sadie2-d1-brir48k.npz, 8 horizontal
directions, broadband onset at -20 dB re peak, 16x upsampled). The fit gives a = 9.3 cm and
matches every measured direction within 25 us, which is below the ITD a listener can tell apart
(about 10 to 20 us only near the front, more to the sides).

Output: a small binary table for the horizontal plane, one direction every 2 degrees (180 of
them). Each direction is a Gaussian-weighted average of the pack directions within 6 degrees
(sigma 1.5 degrees on the sphere), in log magnitude and in ITD, which is how the pack itself is
smoothed. Log magnitudes are stored as int16 hundredths of a dB (0.01 dB steps, far below any
audible change), so the table is 93 KB, 40 KB once the server compresses it.

Layout (little-endian):
    0   char[4]  "SSH1"
    4   uint32   number of directions D
    8   uint32   number of bins K
    12  float32  sample rate of the bins (48000)
    16  uint32   FFT size of the bins (256)
    20  float32  azimuth step in degrees; direction i is at -180 + i * step, positive LEFT
    24  float32  ITD in seconds [D], right-ear arrival minus left-ear arrival
    ..  int16    log magnitude in 0.01 dB [D][2][K], ears (left, right)

Usage: python -I make_hrtf_asset.py sadie2-d1-ku100.npz sadie2-d1-brir48k.npz out.bin
Only numpy is needed.
"""

from __future__ import annotations

import struct
import sys

import numpy as np

STEP_DEG = 2.0
SIGMA_DEG = 1.5
RADIUS_DEG = 6.0


def unit(az_deg: np.ndarray, el_deg: np.ndarray) -> np.ndarray:
    az, el = np.radians(az_deg), np.radians(el_deg)
    return np.stack([np.cos(el) * np.cos(az), np.cos(el) * np.sin(az), np.sin(el)], axis=-1)


SPEED_OF_SOUND = 343.0


def woodworth(az_deg: np.ndarray, radius_m: float) -> np.ndarray:
    """Spherical-head ITD on the horizontal plane, right arrival minus left (positive: left)."""
    lateral = np.arcsin(np.sin(np.radians(az_deg)))
    return radius_m / SPEED_OF_SOUND * (lateral + np.sin(lateral))


def onset_s(ir: np.ndarray, rate: float, up: int = 16) -> float:
    """First crossing of -20 dB re peak of the broadband response, upsampled by FFT."""
    n = 512
    y = np.abs(np.fft.irfft(np.fft.rfft(ir[:n]), n=n * up))
    return float(np.argmax(y >= y.max() * 0.1)) / (rate * up)


def fit_radius(brir_path: str) -> float:
    b = np.load(brir_path, allow_pickle=False)
    ir, az, el = b["ir"].astype(np.float64), b["az_deg"].astype(np.float64), b["el_deg"]
    rate = float(b["sample_rate"])
    rows = [(az[i], onset_s(ir[i, 1], rate) - onset_s(ir[i, 0], rate))
            for i in np.where(np.abs(el) < 1.0)[0]]
    a_deg = np.array([r[0] for r in rows])
    measured = np.array([r[1] for r in rows])
    g = woodworth(a_deg, 1.0)
    radius = float(g @ measured / (g @ g))
    worst = float(np.max(np.abs(radius * g - measured)))
    print(f"head radius fitted to {len(rows)} measured directions: {radius * 100:.2f} cm, "
          f"largest residual {worst * 1e6:.1f} us")
    return radius


def main(src: str, brir: str, dst: str) -> None:
    z = np.load(src, allow_pickle=False)
    az, el = z["az_deg"].astype(np.float64), z["el_deg"].astype(np.float64)
    logmag = z["logmag_db"].astype(np.float64)  # (M, 2, K)
    itd = z["itd_s"].astype(np.float64)
    freqs = z["freqs_hz"].astype(np.float64)
    n_fft = int(round(2 * (freqs.size - 1)))
    rate = float(freqs[1] * n_fft)

    targets = -180.0 + STEP_DEG * np.arange(int(round(360.0 / STEP_DEG)))
    src_v = unit(az, el)
    dst_v = unit(targets, np.zeros_like(targets))
    ang = np.degrees(np.arccos(np.clip(dst_v @ src_v.T, -1.0, 1.0)))  # (D, M)
    w = np.exp(-0.5 * (ang / SIGMA_DEG) ** 2) * (ang <= RADIUS_DEG)
    if np.any(w.sum(axis=1) == 0):
        raise SystemExit("a target direction has no measured neighbour within the radius")
    w /= w.sum(axis=1, keepdims=True)
    out_mag = np.einsum("dm,mek->dek", w, logmag)
    del itd  # see the module docstring: the pack's ITDs are wrong
    out_itd = woodworth(targets, fit_radius(brir))

    with open(dst, "wb") as fh:
        fh.write(b"SSH1")
        fh.write(struct.pack("<IIfIf", targets.size, freqs.size, rate, n_fft, STEP_DEG))
        fh.write(out_itd.astype("<f4").tobytes())
        fh.write(np.round(out_mag * 100.0).astype("<i2").tobytes())
    front = targets.size // 2
    left90 = front + int(90 / STEP_DEG)
    print(f"{dst}: {targets.size} directions, {freqs.size} bins at {rate:.0f} Hz; "
          f"ITD at 0 deg {out_itd[front] * 1e6:.1f} us, at +90 deg {out_itd[left90] * 1e6:.1f} us")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], sys.argv[3])
