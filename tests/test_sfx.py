"""Check SFX gain, headroom and preview data without PSP hardware."""
from fractions import Fraction
from itertools import combinations
from math import cos, sin, sqrt, tau
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import wave

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import glyphtone
import chiptune
import chemical
import sfx
import sfx_tuning as tuning


class SfxTest(unittest.TestCase):
    def test_gain(self):
        pcm = struct.Struct("<3h")
        for source, expected in (
            ((0, 0, 0), (0, 0, 0)),
            ((-2000, 0, 1000), (-5000, 0, 2500)),
            ((-32768, 0, 16384), (-sfx.PEAK, 0, round(sfx.PEAK / 2))),
        ):
            self.assertEqual(pcm.unpack(sfx.amplify(pcm.pack(*source))), expected)

    def test_chiptune_synthesis(self):
        self.assertEqual(sfx.SETS, ("pixel", "arcade", "glyphtone", "chemical"))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            chiptune.generate(root)
            for name in ("pixel", "arcade"):
                self.assertEqual({p.stem for p in (root / name).glob("*.wav")}, set(sfx.ACTIONS))
                for action in sfx.ACTIONS:
                    with self.subTest(theme=name, action=action):
                        path = root / name / f"{action}.wav"
                        self.assertEqual(path.read_bytes(), (sfx.ROOT / name / path.name).read_bytes())
                        notes, _, _ = chiptune.SCORES[name][action]
                        with wave.open(str(path), "rb") as wav:
                            self.assertEqual(wav.getnframes(), round(sfx.RATE * sum(
                                length for _, length, _ in notes) / 1000))
                            data = wav.readframes(wav.getnframes())
                            self.assertEqual(data[:2] + data[-2:], bytes(4))

    def test_glyphtone_synthesis(self):
        self.assertIn("glyphtone", sfx.SETS)
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp) / "generated"
            glyphtone.generate(folder)
            self.assertEqual({p.stem for p in folder.glob("*.wav")}, set(sfx.ACTIONS))
            for action in sfx.ACTIONS:
                with wave.open(str(folder / f"{action}.wav"), "rb") as wav:
                    self.assertEqual((wav.getnchannels(), wav.getsampwidth(), wav.getframerate()),
                                     (1, 2, sfx.RATE))
                    data = wav.readframes(wav.getnframes())
                    self.assertEqual(data, glyphtone.render(*glyphtone.SCORES[action]))
                    with wave.open(str(glyphtone.OUTPUT / f"{action}.wav"), "rb") as source:
                        self.assertEqual(data, source.readframes(source.getnframes()))
                    self.assertEqual(data[:2] + data[-2:], bytes(4))

    def test_prime_parameters(self):
        self.assertEqual(tuning.CORE_FREQUENCY, Fraction(27, 50))
        self.assertEqual(tuning.CORE_PERIOD_MS, Fraction(50000, 27))
        self.assertEqual(chemical.STEP, 103)
        self.assertEqual(len(tuning.PRIMES), 33)
        self.assertEqual(tuning.PRIMES[-1], 137)
        self.assertEqual(tuning.nearest(137 * 137), 137 * 137)
        self.assertEqual(tuning.nearest(139), 138)

        def check(value, unit=1):
            if value == 0:
                return
            fraction = Fraction(value / float(unit)).limit_denominator(1000000)
            self.assertAlmostEqual(float(fraction * unit), value, places=9)
            for n in (fraction.numerator, fraction.denominator):
                self.assertTrue(tuning.allowed(n), (value, n))

        def check_pitch(hz):
            multiple = hz / float(tuning.CORE_FREQUENCY)
            self.assertAlmostEqual(multiple, round(multiple))
            self.assertTrue(tuning.allowed(round(multiple)))

        for scores in chiptune.SCORES.values():
            for notes, duty, bass in scores.values():
                if bass is not None:
                    check_pitch(bass)
                    check(duty)
                for frequency, length, gain in notes:
                    check_pitch(frequency)
                    check(length, tuning.STEP)
                    check(gain)

        for length, _, pulses in glyphtone.SCORES.values():
            check(length, tuning.STEP)
            for start, hz, decay, level, index in pulses:
                check(start, tuning.STEP)
                check_pitch(hz)
                check(decay, tuning.STEP)
                check(level)
                check(index)

        for patch in chemical.PATCHES.values():
            for points in (patch.pitch, patch.envelope, patch.taps):
                times = [chemical.frames(point[0]) for point in points]
                self.assertEqual(times, sorted(set(times)))
                for time, *_ in points:
                    check(time, chemical.STEP)
            check(patch.ring_ms, chemical.STEP)
            for frequency in (patch.metal_hz, patch.band, patch.width, *(f for t, f in patch.pitch)):
                check(frequency, tuning.CORE_FREQUENCY)
            for parameter in (patch.fm, patch.contact, patch.partial, patch.harmonic, patch.follow,
                              patch.noise, patch.ripple, *(a for t, a in patch.envelope)):
                check(parameter)
            for _, level, multiplier in patch.taps:
                check(level)
                check(multiplier)

    def test_chemical(self):
        synth = chemical
        self.assertIn("chemical", sfx.SETS)
        voices = {key: synth.voice(key) for key in "ABCDEFGHIJKLMN"}
        # Compare the first 60 ms at aligned onsets, as in the listening guide.
        units = {}
        for key, samples in voices.items():
            window = samples[:synth.frames(60)]
            norm = sqrt(sum(x * x for x in window))
            self.assertGreater(norm, 0)
            units[key] = [x / norm for x in window]
        for a, b in combinations(units, 2):
            corr = sum(x * y for x, y in zip(units[a], units[b]))
            self.assertLess(abs(corr), .85, (a, b))
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp) / "sounds"
            samples = Path(tmp) / "samples"
            palette = Path(tmp) / "palette.wav"
            phrase = Path(tmp) / "phrase.wav"
            synth.generate(folder, palette, samples, phrase)
            with wave.open(str(phrase), "rb") as wav:
                self.assertEqual(wav.getnframes(), synth.frames(721))
                self.assertEqual(wav.getframerate(), sfx.RATE)
            clips = []
            for key in synth.LETTERS:
                with wave.open(str(samples / f"{key}.wav"), "rb") as wav:
                    self.assertEqual(wav.getnframes(), synth.frames(103))
                    clip = wav.readframes(wav.getnframes())
                    self.assertEqual(clip[:2] + clip[-2:], bytes(4))
                    clips.append(clip)
            with wave.open(str(palette), "rb") as wav:
                self.assertEqual(wav.readframes(wav.getnframes()),
                                 bytes(2 * synth.frames(226.6)).join(clips))
            self.assertEqual({p.stem for p in folder.glob("*.wav")}, set(sfx.ACTIONS))
            for action in sfx.ACTIONS:
                with wave.open(str(folder / f"{action}.wav"), "rb") as wav:
                    data = wav.readframes(wav.getnframes())
                    self.assertEqual(data, synth.render(*synth.SCORES[action], voices))
                    with wave.open(str(synth.OUTPUT / f"{action}.wav"), "rb") as source:
                        self.assertEqual(data, source.readframes(source.getnframes()), action)
                    self.assertEqual(data[:2] + data[-2:], bytes(4))

    def test_chemical_contact(self):
        # The low K and descending I should have a sharp onset and a brief
        # audible resonance even while their main envelopes are rising.
        synth = chemical
        for key in "KI":
            with self.subTest(voice=key):
                data = synth.voice(key)[:synth.frames(10)]
                energy = sum(x * x for x in data)
                onset = sum(x * x for x in data[:synth.frames(1)])
                self.assertGreater(onset, .08 * energy)
                phase = tau * synth.PATCHES[key].metal_hz / sfx.RATE

                def amplitude(window):
                    power = sum(sum(x * fn(i * phase) for i, x in enumerate(window)) ** 2
                                for fn in (cos, sin))
                    return 2 * sqrt(power) / len(window)

                # The click should clear quickly so the kick can sound lower.
                attack = amplitude(data[:synth.frames(2)])
                self.assertGreater(attack, .2)
                self.assertLess(amplitude(data[synth.frames(2):]), .25 * attack)

    def test_chemical_separation(self):
        synth = chemical
        voices = {k: synth.voice(k) for k in synth.LETTERS}
        step = synth.frames(103)
        self.assertEqual([(k, t) for k, t, _ in synth.SCORES["move"][2]], [("G", 0), ("I", 103)])
        self.assertEqual([(k, t) for k, t, _ in synth.SCORES["flip"][2]], [("C", 0), ("I", 103)])
        for t in (0, 95, 100, 102.999):
            with self.assertRaises(ValueError):
                synth.render(206, -24, [("C", 0, 1), ("I", t, 1)], voices)

        # M and N may decay across the beat. Compare the rendered tail
        # against the first voice alone, with the second voice muted.
        for key in "MN":
            with self.subTest(voice=key):
                self.assertGreater(len(voices[key]), step)
                tail = synth.render(206, -24, [(key, 0, 1), ("H", 103, 0)], voices)
                self.assertTrue(any(tail[2 * step:]))
                self.assertEqual(tail, synth.render(206, -24, [(key, 0, 1)], voices))

        # The three bursts remain distinct inside a single 103 ms beat.
        clap = synth.voice("M")
        bursts = [sum(x * x for x in clap[synth.frames(t):synth.frames(t + 10)])
                  for t in range(0, 100, 10)]
        for hit, gap in ((0, 2), (4, 6), (8, 7)):
            self.assertGreater(bursts[hit], 4 * bursts[gap])

    def test_chemical_khop(self):
        synth = chemical
        samples = synth.voice("I")
        self.assertFalse(any(samples[synth.frames(70.04) + 1:synth.frames(92.7)]))
        # The brief closure sweeps down independently of the vowel.
        for start, expected in ((2, 825), (11, 725), (92.7, 2950), (96.82, 2775)):
            window = samples[synth.frames(start):synth.frames(start + 4)]
            self.assertGreater(max(map(abs, window)), .08)

            def power(hz):
                phase = tau * hz / sfx.RATE
                return sum(sum(x * fn(i * phase) for i, x in enumerate(window)) ** 2
                           for fn in (cos, sin))

            peak = max(range(500, 3400, 25), key=power)
            self.assertAlmostEqual(peak, expected, delta=75)

    def test_chemical_levels(self):
        # Post-gain RMS floors allow for the limiter on the loudest peaks.
        floors = dict(move=-17, open=-14, back=-15, flip=-17.5, saved=-15)
        for key, db in floors.items():
            with self.subTest(action=key):
                data = sfx.read_clip("chemical", key)
                samples = struct.unpack(f"<{len(data) // 2}h", data)
                rms = sqrt(sum(x * x for x in samples) / len(samples)) / 32767
                self.assertGreater(rms, 10 ** (db / 20))
                self.assertLess(max(map(abs, samples)), sfx.PEAK)

    def test_action_loudness(self):
        for action in sfx.ACTIONS:
            with wave.open(str(sfx.ROOT / "chemical" / f"{action}.wav"), "rb") as ref:
                original = ref.readframes(ref.getnframes())
            self.assertEqual(sfx.read_clip("chemical", action), sfx.amplify(original))
            target = sfx.reference_energy(action)
            for name in sfx.SETS:
                with self.subTest(theme=name, action=action):
                    data = sfx.read_clip(name, action)
                    samples = struct.unpack(f"<{len(data) // 2}h", data)
                    with wave.open(str(sfx.ROOT / name / f"{action}.wav"), "rb") as wav:
                        self.assertEqual(len(samples), wav.getnframes())
                    self.assertLessEqual(max(map(abs, samples)), sfx.PEAK)
                    self.assertAlmostEqual(sfx.weighted_energy(samples) / target, 1, delta=0.02)

    def test_chemical_timing(self):
        synth = chemical
        self.assertEqual(set(synth.PATCHES), set(synth.LETTERS))
        self.assertEqual(set(synth.SCORES), set(sfx.ACTIONS))
        used = set()
        for name, (duration, _, events) in synth.SCORES.items():
            self.assertLessEqual(duration, 500)
            self.assertEqual(duration, 103 * len(events))
            self.assertEqual([t for _, t, _ in events], [i * 103 for i in range(len(events))], name)
            self.assertEqual([synth.frames(t) for _, t, _ in events],
                             [0, 4542, 9085, 13627][:len(events)])
            used.update(key for key, _, _ in events)
        self.assertEqual(used, set("GKCNHI"))

        # Track the synthesized N itself. Its strongest region should arrive
        # well after the first 19 ms, without a second metallic attack.
        samples = synth.voice("N")

        def window(ms, length=10):
            return samples[synth.frames(ms):synth.frames(ms + length)]

        def power(ms, hz):
            phase = tau * hz / sfx.RATE
            data = window(ms, 15)
            return sum(sum(x * fn(i * phase) for i, x in enumerate(data)) ** 2
                       for fn in (cos, sin))

        energy = [sum(x * x for x in window(ms)) for ms in range(0, 100, 10)]
        self.assertIn(energy.index(max(energy)), (5, 6, 7))
        self.assertLess(energy[0], max(energy) * .1)
        for ms, expected in ((4, 750), (40, 1150), (78, 1450)):
            dominant = max(range(500, 1800, 25), key=lambda hz: power(ms, hz))
            self.assertAlmostEqual(dominant, expected, delta=75)

    def test_preview_matches_bank(self):
        with tempfile.TemporaryDirectory() as tmp:
            sfx.previews(Path(tmp))
            for name in sfx.SETS:
                with wave.open(str(Path(tmp) / f"{name}.wav"), "rb") as preview:
                    for action in sfx.ACTIONS:
                        data = sfx.read_clip(name, action)
                        self.assertEqual(preview.readframes(len(data) // 2), data)
                        peak = max(abs(x) for x, in struct.iter_unpack("<h", data))
                        self.assertTrue(0 < peak <= sfx.PEAK, (name, action, peak))
                        preview.readframes(sfx.RATE // 3)


if __name__ == "__main__":
    unittest.main()
