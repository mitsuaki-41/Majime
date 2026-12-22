"""Export editable mono WAVs for PSP, or render listening previews."""
import argparse
from functools import lru_cache
from pathlib import Path
import struct
import sys
import wave


ROOT = Path(__file__).resolve().parents[1] / "assets" / "sfx"
SETS = ("pixel", "arcade", "glyphtone", "chemical")
ACTIONS = ("move", "open", "back", "flip", "saved")
RATE = 44100
GAIN = 2.5  # Approximately +8 dB, applied only to UI sounds.
PEAK = round(0.90 * 32767)


def amplify(data):
    # Use one gain for the whole clip to preserve its attack and decay.
    pcm = struct.Struct(f"<{len(data) // 2}h")
    samples = pcm.unpack(data)
    gain = min(GAIN, PEAK / max(1, max(map(abs, samples))))
    return pcm.pack(*(round(sample * gain) for sample in samples))


def weighted_energy(samples):
    # BS.1770 K-weighting at 44.1 kHz, high shelf then high-pass.
    # Compare the energy of one button press, including silence after
    # shorter clips, so a 30 ms click can match a 200 ms sequence.
    values = samples
    for b0, b1, b2, a1, a2 in (
        (1.5308412301, -2.6509799952, 1.1690790799, -1.6636551133, 0.7125954281),
        (1, -2, 1, -1.9891696736, 0.9891990358),
    ):
        out = []
        z1 = z2 = 0.0
        for x in values:
            y = b0 * x + z1
            z1, z2 = b1 * x - a1 * y + z2, b2 * x - a2 * y
            out.append(y)
        values = out
    return sum(x * x for x in values)


def match_level(data, target):
    pcm = struct.Struct(f"<{len(data) // 2}h")
    samples = pcm.unpack(data)
    energy = weighted_energy(samples)
    if not energy or not target:
        return data
    # Follow peaks in both directions. Reduce gain just before a peak and
    # release it smoothly afterwards, keeping the original timing and pitch.
    envelope = list(map(abs, samples))
    for indices, ms in ((range(len(samples)), 4), (reversed(range(len(samples))), 1)):
        decay = 0.5 ** (1000 / (RATE * ms))
        peak = 0.0
        for i in indices:
            peak = envelope[i] = max(envelope[i], peak * decay)
    ceiling = [PEAK / max(1, peak) for peak in envelope]
    gain = (target / energy) ** 0.5
    for _ in range(12):
        output = [round(x * min(gain, limit)) for x, limit in zip(samples, ceiling)]
        energy = weighted_energy(output)
        if not energy or abs(energy / target - 1) < 0.01:
            break
        gain *= (target / energy) ** 0.5
    return pcm.pack(*output)


@lru_cache(maxsize=len(ACTIONS))
def reference_energy(action):
    reference = read_clip("chemical", action)
    return weighted_energy(struct.unpack(f"<{len(reference) // 2}h", reference))


def read_clip(name, action):
    path = ROOT / name / f"{action}.wav"
    with wave.open(str(path), "rb") as wav:
        if (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) != (1, 2, RATE):
            raise ValueError(f"{path}: expected 44.1 kHz, mono, 16-bit PCM")
        frames = wav.getnframes()
        if not 0 < frames <= RATE // 2:
            raise ValueError(f"{path}: expected a sound up to 500 ms long")
        data = wav.readframes(frames)
        if len(data) != frames * 2:
            raise ValueError(f"{path}: incomplete PCM data")
        if name == "chemical":
            return amplify(data)
        return match_level(data, reference_energy(action))


def export(folder):
    for name in SETS:
        theme = folder / name.capitalize()
        theme.mkdir(parents=True, exist_ok=True)
        for action in ACTIONS:
            data = read_clip(name, action)
            with wave.open(str(theme / f"{action}.wav"), "wb") as wav:
                wav.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
                wav.writeframes(data)


def previews(folder):
    folder.mkdir(parents=True, exist_ok=True)
    for name in SETS:
        with wave.open(str(folder / f"{name}.wav"), "wb") as wav:
            wav.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
            for action in ACTIONS:
                wav.writeframes(read_clip(name, action))
                wav.writeframes(bytes(2 * (RATE // 3)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--preview", type=Path)
    mode.add_argument("--export", type=Path)
    args = parser.parse_args()
    try:
        if args.preview:
            previews(args.preview)
        else:
            export(args.export)
    except (ValueError, OSError, EOFError, wave.Error) as error:
        sys.exit(f"sfx: {error}")
