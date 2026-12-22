"""Synthesize Chemical from parameter curves. No recorded samples are used."""
import argparse
from dataclasses import dataclass, replace
from functools import lru_cache
from math import cos, exp, sin, sqrt, tanh, tau
from pathlib import Path
from random import Random
import struct
import wave

from sfx_tuning import STEP, beat_ms, harmonic_hz, nearest, ratio


RATE = 44100
OUTPUT = Path(__file__).resolve().parents[1] / "assets/sfx/chemical"
LETTERS = "ABCDEFGHIJKLMN"


# Shared synthesis controls. Only the input landmarks are approximate.
CLICK_HZ = harmonic_hz(3600)
CLICK_DEPTH = ratio(2.7)
CLICK_SWEEP = beat_ms(.75)
CLICK_GAIN = ratio(.74)
CLICK_DECAY = beat_ms(.92)
RISE = beat_ms(.16)
FM_RATIO = ratio(sqrt(2))
RING_DEPTH = ratio(1.2)
RING_DECAY = beat_ms(2.8)
OVERTONE_GAIN = ratio(.22)
OVERTONE_RATIO = ratio(2.71)
OVERTONE_DECAY = beat_ms(4)
PITCH_DRIFT = ratio(.025)
FM_DECAY = beat_ms(5.5)
PARTIAL_DECAY = beat_ms(14)
RELEASE = beat_ms(2)
CUT_FADE = beat_ms(6)
DC_GAIN = ratio(.01)
KNEE = ratio(.68)
BANK_PEAK = ratio(.357)
PALETTE_GAP = beat_ms(220)


PHRASE = "KLMNHKI"
PHRASE_LEVELS = (1, .41, 1.17, .8, 1.22, 1, 1.02)


@dataclass(frozen=True)
class Patch:
    # Input times are percentages of a beat. Tuned times are milliseconds.
    pitch: tuple
    envelope: tuple
    fm: float = .3
    # Gain of the impact and its resonant frequency in Hz. The slower body
    # has its own envelope so it cannot damp the first millisecond.
    contact: float = .36
    metal_hz: float = 1690
    ring_ms: float = 7.4
    partial: float = .1
    harmonic: float = 2.71
    # Fraction of pitch movement followed by the noise resonance.
    follow: float = 0.
    noise: float = .04
    band: float = 3200
    width: float = 850
    ripple: float = .08
    # Relative time, strength and frequency ratio of each excitation.
    taps: tuple = ((0, 1., 1.),)

    def tuned(self):
        return replace(self,
            pitch=tuple((beat_ms(t), harmonic_hz(f)) for t, f in self.pitch),
            envelope=tuple((beat_ms(t), ratio(a)) for t, a in self.envelope),
            taps=tuple((beat_ms(t), ratio(a), ratio(r)) for t, a, r in self.taps),
            fm=ratio(self.fm), contact=ratio(self.contact), metal_hz=harmonic_hz(self.metal_hz),
            ring_ms=beat_ms(self.ring_ms), partial=ratio(self.partial), harmonic=ratio(self.harmonic),
            follow=ratio(self.follow), noise=ratio(self.noise), band=harmonic_hz(self.band),
            width=harmonic_hz(self.width), ripple=ratio(self.ripple))


# The six Phone (4a) positions use measured contours, rounded to sparse
# time and frequency landmarks. The other eight are variations for the A–N palette.
LANDMARKS = {
    "K": Patch(((0, 525), (3.6, 292), (9, 267), (21, 223), (63, 203)),
               ((0, 0), (.65, .88), (4, 1), (12, .62), (20, .56), (32, .28),
                (52, .13), (76, .026), (91, 0)),
               contact=1.62, metal_hz=1620, ring_ms=1.15, fm=.39, partial=.66,
               harmonic=2.04, noise=.05, band=680, width=360),
    "L": Patch(((0, 6530), (3, 6060), (20, 7330)),
               ((0, 0), (.3, 1), (1.5, .76), (3, .03), (14, .11), (47, .055), (98, 0)),
               contact=.61, metal_hz=5670, ring_ms=1.3, fm=.12, partial=0,
               noise=.7, band=6980, width=1160, follow=.62),
    # A fast dip and rebound inside each clap. The third dip lands near
    # the starting pitch of N before the next beat.
    "M": Patch(((0, 2130), (2.8, 888), (6, 916), (10, 2830), (16, 1580), (32, 1060)),
               ((0, 0), (.55, .46), (2.5, 1), (6, .98), (10, .36), (14, .16),
                (23, .21), (43, .07), (52, 0)),
               contact=.52, metal_hz=1780, ring_ms=2.6, fm=.76, partial=.27,
               noise=.36, band=2420, width=825, follow=.58,
               taps=((0, 1, 1), (40, .7, 1.85), (84, .82, .81))),
    "N": Patch(((0, 712), (15, 760), (32, 974), (49, 1160), (65, 1340),
                (83, 1440), (95, 1470), (154, 1360)),
               ((0, 0), (10, .2), (21, .61), (33, .29), (42, .75), (64, 1),
                (77, .78), (92, .42), (106, .21), (128, .076), (160, 0)),
               contact=.06, metal_hz=1870, ring_ms=2.8, fm=.13, partial=.03, noise=.028,
               band=1160, width=320, ripple=.18),
    "H": Patch(((0, 4890), (5, 4680), (13, 4420), (24, 4090)),
               ((0, 0), (.5, 1), (5, .91), (10, .42), (18, .12), (39, 0)),
               contact=.34, metal_hz=3430, ring_ms=2, fm=.15, partial=.018,
               noise=.082, band=4920, width=480, follow=.8,
               taps=((0, 1, 1), (20, .15, 1), (40, .087, 1))),
    # I ("khop"): close the hollow vowel before the short descending
    # chirp at 90% of the beat. Retune the same oscillator during the silence.
    "I": Patch(((0, 854), (5, 820), (13, 721), (19, 870), (22, 778), (42, 830),
                (68, 802), (89, 3020), (93, 2880), (98, 2660)),
               ((0, 0), (.5, .87), (3, 1), (7, .94), (13, .39), (18, .14),
                (21, .3), (25, .075), (30, .11), (34, .049), (42, .09), (53, .021),
                (61, .046), (68, 0), (90, 0), (90.65, .265), (94, .18), (98, .09)),
               contact=.79, metal_hz=2470, ring_ms=1.5, fm=.2, partial=.235,
               harmonic=3, noise=.028, band=950, width=320, ripple=.035),
    "A": Patch(((0, 188), (43, 288), (75, 364)),
               ((0, 0), (4, .42), (34, .62), (67, 1), (99, 0)),
               contact=.52, metal_hz=1190, fm=1.1, partial=.55, noise=.13,
               band=530, width=170, ripple=.57),
    "B": Patch(((0, 2240), (6, 585), (15, 2160), (29, 1300)),
               ((0, 0), (1, 1), (6, .65), (13, .75), (25, .23), (49, 0)),
               contact=.65, metal_hz=2080, ring_ms=2.6, fm=.73, noise=.33,
               band=2600, width=660, follow=.84, taps=((0, 1, 1), (24, .48, 1.26))),
    "C": Patch(((0, 2180), (9, 1990), (40, 1970)),
               ((0, 0), (.35, 1), (4, .72), (11, .31), (44, 0)),
               contact=.72, metal_hz=2010, fm=1.25, partial=.31),
    "D": Patch(((0, 380), (16, 370)),
               ((0, 0), (.46, 1), (6, .63), (15, .14), (29, 0)),
               contact=.8, metal_hz=1090, fm=.97, partial=.37, taps=((0, .78, 1), (20, 1, 1.46))),
    "E": Patch(((0, 2240), (5, 720), (10, 2470), (17, 995), (22, 1980)),
               ((0, 0), (.8, 1), (6, .38), (11, .61), (16, .21), (32, 0)),
               contact=.57, metal_hz=1930, ring_ms=2, fm=.59, noise=.38,
               band=2360, width=990, follow=.73,
               taps=((0, 1, 1), (19, .7, 1.35), (42, .41, .87))),
    "F": Patch(((0, 3300), (78, 3460)),
               ((0, 0), (9, .14), (35, .61), (71, 1), (86, 0)),
               fm=.13, partial=.025, ripple=.15),
    "G": Patch(((0, 2580), (1.7, 1730), (5, 450)),
               ((0, 0), (.14, 1), (1.6, .38), (4, .065), (18, 0)),
               contact=.86, metal_hz=2260, fm=1.38, noise=.29),
    "J": Patch(((0, 397), (24, 196)),
               ((0, 0), (.5, 1), (5, .55), (14, .17), (29, 0)),
               contact=.63, metal_hz=1300, fm=1.08, taps=((0, 1, 1), (16, .46, 1), (49, .34, 1))),
}


PATCHES = {key: patch.tuned() for key, patch in LANDMARKS.items()}


def sequence(letters, levels):
    if len(letters) != len(levels):
        raise ValueError("each voice needs a level")
    return [(letter, i * STEP, ratio(level)) for i, (letter, level) in enumerate(zip(letters, levels))]


def score(letters, levels, rms_db):
    return STEP * len(letters), rms_db, sequence(letters, levels)


SCORES = {
    "move": score("GI", [1, .34], -24),
    "open": score("KI", [1, .97], -21),
    "back": score("I", [1], -22),
    "flip": score("CI", [1, .44], -24),
    "saved": score("NHKI", [.68, .55, 1, .93], -22),
}


def frames(ms):
    return round(ms * RATE / 1000)


@lru_cache(maxsize=1)
def texture():
    """Evolve two reacting concentrations on a ring, then scan the final pattern."""
    n = nearest(96)
    du, dv, feed, loss = map(ratio, (.16, .08, .035, .095))
    initial_u, initial_v = ratio(.5), ratio(.25)
    u, v = [1.] * n, [0.] * n
    for center, width in ((8, 4), (43, 6), (73, 3)):
        center, width = nearest(center), nearest(width)
        for i in range(center - width, center + width):
            u[i], v[i] = initial_u, initial_v
    for _ in range(nearest(700)):
        # Gray-Scott reaction and nearest-neighbour diffusion, periodic edges.
        a, b = [], []
        for i, (x, y) in enumerate(zip(u, v)):
            j = (i + 1) % n
            reaction = x * y * y
            a.append(x + du * (u[i - 1] + u[j] - 2 * x) - reaction + feed * (1 - x))
            b.append(y + dv * (v[i - 1] + v[j] - 2 * y) + reaction - loss * y)
        u, v = a, b
    peak = max(v)
    return [y / peak for y in v]


def smooth(x):
    x = min(1., max(0., x))
    return x * x * (3 - 2 * x)


def curve(points, t):
    for (t0, a), (t1, b) in zip(points, points[1:]):
        if t <= t1:
            return a + (b - a) * smooth((t - t0) / (t1 - t0))
    return points[-1][1]


def impact(t, hz, ring_ms):
    """A contact click and rapidly damped, inharmonic metal resonance."""
    phase = tau * hz * t / 1000
    click = sin(tau * (CLICK_HZ * t / 1000 + CLICK_DEPTH * (1 - exp(-t / CLICK_SWEEP))))
    ring = sin(phase - RING_DEPTH * cos(FM_RATIO * phase) * exp(-t / RING_DECAY))
    ring += OVERTONE_GAIN * sin(phase * OVERTONE_RATIO) * exp(-t / OVERTONE_DECAY)
    return smooth(t / RISE) * (CLICK_GAIN * click * exp(-t / CLICK_DECAY) + ring * exp(-t / ring_ms))


def excite(samples, patch, onset, level, ratio, rng):
    """Render a strike through its release, including any tail after the beat."""
    offset = frames(onset)
    size = frames(patch.envelope[-1][0])
    phase = angle = u = v = 0.
    pattern = texture()
    # Two smoothed noise streams modulated in quadrature around the band centre.
    pole = exp(-tau * patch.width / RATE)
    drive = sqrt(3 * (1 - pole * pole))
    fade = frames(RELEASE)
    dc = 0.
    for i in range(size):
        t = i * 1000 / RATE
        pos = (len(pattern) - 1) * i / size
        j = int(pos)
        drift = pattern[j] + (pattern[j + 1] - pattern[j]) * smooth(pos - j)
        drift = patch.ripple * (drift - .5)
        hz = ratio * curve(patch.pitch, t) * (1 + PITCH_DRIFT * drift)
        phase += tau * hz / RATE
        edge = exp(-t / FM_DECAY)
        tone = sin(phase - patch.fm * edge * cos(FM_RATIO * phase))
        tone += patch.partial * sin(patch.harmonic * phase) * exp(-t / PARTIAL_DECAY)
        u = pole * u + drive * rng.uniform(-1, 1)
        v = pole * v + drive * rng.uniform(-1, 1)
        # Integrate the moving noise centre just like the pitched oscillator.
        noise = u * cos(angle) + v * sin(angle)
        centre = patch.band + patch.follow * (hz - patch.band)
        angle += tau * centre / RATE
        body = (1 - patch.noise) * tone + patch.noise * noise
        release = smooth((size - i - 1) / fade)
        envelope = curve(patch.envelope, t)
        # Reset the DC filter at each rest so it cannot ring into another note.
        if envelope == 0:
            dc = 0.
            continue
        attack = patch.contact * impact(t, patch.metal_hz * ratio, patch.ring_ms)
        sample = attack + body * envelope * (1 + drift)
        dc += DC_GAIN * (sample - dc)
        samples[offset + i] += level * release * (sample - dc)


def voice(letter):
    patch = PATCHES[letter]
    starts = [frames(t) for t, _, _ in patch.taps]
    if starts != sorted(set(starts)) or starts[0] != 0 or starts[-1] >= frames(STEP):
        raise ValueError("strikes must start separately within the beat")
    end = starts[-1] + frames(patch.envelope[-1][0])
    samples = [0.] * max(frames(STEP), end)
    rng = Random(ord(letter))
    for event in patch.taps:
        excite(samples, patch, *event, rng)
    peak = max(map(abs, samples))
    return [x / peak for x in samples]


def render(duration, rms_db, events, voices, *, peak=BANK_PEAK):
    samples = [0.] * frames(duration)
    # Reserve the beat for the attack. A longer release may ring across it.
    next_onset = 0
    for letter, start, gain in events:
        offset = frames(start)
        if start < next_onset or offset >= len(samples):
            raise ValueError("voice starts must be at least one beat apart")
        note = voices[letter]
        size = min(len(note), len(samples) - offset)
        fade = frames(CUT_FADE) if size < len(note) else 0
        for i, sample in enumerate(note[:size]):
            if fade and i >= size - fade:
                sample *= smooth((size - i - 1) / fade)
            samples[offset + i] += gain * sample
        next_onset = start + STEP
    rms = sqrt(sum(x * x for x in samples) / len(samples))
    # A smooth knee only on the highest peaks leaves headroom for the
    # bank gain without turning down the whole clip for one noise spike.
    gain = ratio(10 ** (rms_db / 20)) / rms
    knee = KNEE * peak
    span = peak - knee

    def pcm(x):
        x *= gain
        if abs(x) > knee:
            y = knee + span * tanh((abs(x) - knee) / span)
            x = y if x >= 0 else -y
        return round(32767 * x)

    return struct.pack(f"<{len(samples)}h", *map(pcm, samples))


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wav:
        wav.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        wav.writeframes(data)


def generate(folder, palette=None, samples=None, phrase=None):
    voices = {key: voice(key) for key in LETTERS}
    for name, score in SCORES.items():
        write(folder / f"{name}.wav", render(*score, voices))
    if phrase:
        events = sequence(PHRASE, PHRASE_LEVELS)
        write(phrase, render(STEP * len(events), -15, events, voices, peak=ratio(.85)))
    if palette or samples:
        # Standalone samples skip the 2.5x gain used by the PSP sound bank.
        clips = {key: render(STEP, -18, [(key, 0, 1)], voices, peak=ratio(.72)) for key in LETTERS}
        if samples:
            for key, data in clips.items():
                write(samples / f"{key}.wav", data)
        if palette:
            write(palette, bytes(2 * frames(PALETTE_GAP)).join(clips.values()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=OUTPUT, help="directory for the five WAVs")
    parser.add_argument("--palette", type=Path, help="optional A through N preview WAV")
    parser.add_argument("--samples", type=Path, help="optional directory for individual A–N WAVs")
    parser.add_argument("--phrase", type=Path, help="optional KLMNHKI synthesis preview WAV")
    args = parser.parse_args()
    generate(args.output, args.palette, args.samples, args.phrase)
