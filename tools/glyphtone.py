"""Synthesize the five original Glyphtone UI sounds with Python's standard library."""
import argparse
from math import exp, sin, sqrt, tau
from pathlib import Path
from random import Random
import struct
import wave

from sfx_tuning import beat_ms, harmonic_hz, ratio


RATE = 44100
OUTPUT = Path(__file__).resolve().parents[1] / "assets/sfx/glyphtone"

# Duration (% of beat), RMS (dBFS), then (onset %, carrier Hz, decay %, level, FM index).
LANDMARKS = {
    # A single dry contact for repeated navigation.
    "move": (32, -28, [(0, 1620, 8, 1, 1.4)]),
    # Two flashes with a brighter, longer second strike.
    "open": (118, -25, [(0, 1190, 12, .79, 2.3), (33, 1790, 28, 1, 1.75)]),
    # Reverse the gesture and damp the last strike.
    "back": (78, -26, [(0, 1580, 9, .86, 1.7), (21, 910, 17, 1, 2.65)]),
    # Closely spaced ticks fuse into a scanning sound.
    "flip": (86, -26, [(0, 1080, 9, .78, 2.8), (10, 1520, 7, .6, 2.5),
                       (22, 2090, 7, .54, 1.7), (37, 1340, 15, 1, 2.2)]),
    # A pair of short contacts, a gap, then a ringing confirmation.
    "saved": (176, -25, [(0, 1330, 10, .8, 2.1), (18, 1330, 9, .57, 1.9),
                         (65, 1680, 34, 1, 1.5)]),
}


SCORES = {
    name: (beat_ms(length), db,
           [(beat_ms(t), harmonic_hz(hz), beat_ms(decay), ratio(level), ratio(index))
            for t, hz, decay, level, index in pulses])
    for name, (length, db, pulses) in LANDMARKS.items()
}
FM_RATIO = ratio(sqrt(2))
FM_DECAY = ratio(.42)
RING_RATIO = ratio(2.71)
RING_LEVEL = ratio(.22)
RING_DECAY = beat_ms(7)
CLICK_HZ = harmonic_hz(3600)
CLICK_DEPTH = ratio(2.7)
CLICK_SWEEP = beat_ms(.75)
CLICK_LEVEL = ratio(.72)
CLICK_DECAY = beat_ms(.93)
NOISE_LEVEL = ratio(.41)
NOISE_DECAY = beat_ms(3.4)
ATTACK = beat_ms(.17)
HIGH_PASS = harmonic_hz(220)
FADE = beat_ms(4)


def pulse(samples, start, hz, decay, level, index, rng):
    offset = round(RATE * start / 1000)
    # A short, repeating packet of 4-bit noise, held for four samples per step.
    packet = [rng.randrange(-7, 8) / 7 for _ in range(29)]
    phase = 0.0
    for i in range(len(samples) - offset):
        ms = i * 1000 / RATE
        if ms > 5 * decay:
            break
        # Inharmonic FM sidebands die out faster than the carrier.
        mod = sin(tau * hz * FM_RATIO * ms / 1000)
        phase += tau * hz / RATE * (1 + index * exp(-ms / (decay * FM_DECAY)) * mod)
        ring = sin(phase) + RING_LEVEL * sin(tau * hz * RING_RATIO * ms / 1000) * exp(-ms / RING_DECAY)
        # High click sweeps down from 7.2 kHz to 3.6 kHz within a few ms.
        click = sin(tau * (CLICK_HZ * ms / 1000 + CLICK_DEPTH * (1 - exp(-ms / CLICK_SWEEP))))
        noise = packet[(i // 4) % len(packet)]
        value = ring * exp(-ms / decay) + CLICK_LEVEL * click * exp(-ms / CLICK_DECAY)
        value += NOISE_LEVEL * noise * exp(-ms / NOISE_DECAY)
        samples[offset + i] += level * min(1, ms / ATTACK) * value


def render(duration, rms_db, pulses):
    rng = Random(4105)
    samples = [0.0] * round(duration * RATE / 1000)
    for event in pulses:
        pulse(samples, *event, rng)
    # Remove low-frequency thumps from the stepped noise and abrupt attacks.
    pole = exp(-tau * HIGH_PASS / RATE)
    low = 0.0
    for i, sample in enumerate(samples):
        low += (1 - pole) * (sample - low)
        samples[i] -= low
    # Taper the last few milliseconds so the buffer ends at zero even on a short tail.
    fade = round(FADE * RATE / 1000)
    for i in range(fade):
        samples[-1 - i] *= i / fade
    rms = sqrt(sum(x * x for x in samples) / len(samples))
    scale = min(ratio(10 ** (rms_db / 20)) / rms, ratio(.34) / max(map(abs, samples)))
    return struct.pack(f"<{len(samples)}h", *(round(x * scale * 32767) for x in samples))


def generate(folder):
    folder.mkdir(parents=True, exist_ok=True)
    for action, score in SCORES.items():
        with wave.open(str(folder / f"{action}.wav"), "wb") as wav:
            wav.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
            wav.writeframes(render(*score))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=OUTPUT, help="directory for the five WAV files")
    generate(parser.parse_args().output)
