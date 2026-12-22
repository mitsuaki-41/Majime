"""Render Pixel's rounded beeps and Arcade's pulse/triangle effects."""
import argparse
from math import exp, sin, sqrt, tau
from pathlib import Path
import struct
import wave

from sfx_tuning import beat_ms, harmonic_hz, ratio


RATE = 44100
OUTPUT = Path(__file__).resolve().parents[1] / "assets/sfx"

# (MIDI pitch, percent of one beat, relative level). Pixel uses the note
# sequence and harmonic balance measured from the original five WAV files.
PIXEL = {
    "move": [(75, 29, 1)],
    "open": [(70, 30, .8), (77, 48, 1)],
    "back": [(68, 30, .8), (63, 40, 1)],
    "flip": [(72, 22, .9), (75, 22, 1), (79, 39, .95)],
    "saved": [(63, 33, .79), (70, 33, .92), (75, 33, .98), (82, 83, 1)],
}
# Melody, pulse duty and stepped triangle bass note.
ARCADE = {
    "move": ([(76, 32, 1)], .25, 52),
    "open": ([(64, 34, 1), (71, 34, 1), (76, 53, 1)], .25, 52),
    "back": ([(71, 38, 1), (64, 54, 1)], .5, 52),
    "flip": ([(57, 21, 1), (64, 21, 1), (69, 22, 1), (73, 34, 1)], .125, 45),
    "saved": ([(60, 42, 1), (64, 42, 1), (67, 42, 1), (74, 42, 1), (79, 103, 1)], .25, 48),
}


def note_hz(note):
    return harmonic_hz(440 * 2 ** ((note - 69) / 12))


def score(melody):
    return [(note_hz(note), beat_ms(length), ratio(level)) for note, length, level in melody]


SCORES = {
    "pixel": {name: (score(notes), None, None) for name, notes in PIXEL.items()},
    "arcade": {name: (score(notes), ratio(duty), note_hz(bass))
               for name, (notes, duty, bass) in ARCADE.items()},
}

PARTIALS = [(n, ratio(gain)) for n, gain in ((1, 1), (2, .061), (3, .184), (5, .08), (7, .03))]
PIXEL_ATTACK = beat_ms(1.4)
PIXEL_DECAY = beat_ms(7)
PIXEL_SUSTAIN = ratio(.57)
PIXEL_RELEASE = ratio(.42)
ARCADE_ATTACK = beat_ms(1.3)
ARCADE_RELEASE = beat_ms(4)
ARCADE_DECAY = ratio(1.65)
NOISE_DECAY = beat_ms(2.44)
BASS_GAIN = ratio(.7)
NOISE_GAIN = ratio(.32)
FILTER_GAIN = ratio(.53)


def render(notes, duty, bass):
    samples = []
    elapsed = 0
    noise = 0x7135
    for hz, length, level in notes:
        elapsed += length
        # Round only at the absolute boundary to avoid drift in an arpeggio.
        size = round(elapsed * RATE / 1000) - len(samples)
        for i in range(size):
            ms = i * 1000 / RATE
            remaining = (size - 1 - i) * 1000 / RATE
            phase = hz * i / RATE
            if duty is None:
                tone = sum(gain * sin(tau * n * phase) for n, gain in PARTIALS)
                env = PIXEL_SUSTAIN + (1 - PIXEL_SUSTAIN) * exp(-ms / PIXEL_DECAY)
                # Rounded attack and long release on the last chime.
                edge = min(1, ms / PIXEL_ATTACK, remaining / (length * PIXEL_RELEASE))
                sample = tone * env * edge * edge * (3 - 2 * edge)
            else:
                pulse = ((phase % 1 < duty) - duty) / sqrt(duty * (1 - duty))
                triangle = round((4 * abs((bass * i / RATE) % 1 - .5) - 1) * 15) / 15
                if i % 8 == 0:
                    noise = (noise >> 1) | (((noise ^ (noise >> 1)) & 1) << 14)
                hiss = ((noise & 1) * 2 - 1) * exp(-ms / NOISE_DECAY)
                env = min(1, ms / ARCADE_ATTACK, remaining / ARCADE_RELEASE)
                tone = (pulse + BASS_GAIN * triangle + NOISE_GAIN * hiss) * exp(-ARCADE_DECAY * i / size)
                sample = FILTER_GAIN * tone * env + (1 - FILTER_GAIN) * (samples[-1] if samples else 0)
            samples.append(level * sample)
    samples[-1] = 0
    # sfx.py matches the energy of each operation to Chemical at export.
    scale = ratio(.25) * 32767 / max(map(abs, samples))
    return struct.pack(f"<{len(samples)}h", *(round(x * scale) for x in samples))


def generate(folder):
    for theme, actions in SCORES.items():
        target = folder / theme
        target.mkdir(parents=True, exist_ok=True)
        for action, params in actions.items():
            with wave.open(str(target / f"{action}.wav"), "wb") as wav:
                wav.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
                wav.writeframes(render(*params))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=OUTPUT, help="parent of pixel/ and arcade/")
    generate(parser.parse_args().output)
