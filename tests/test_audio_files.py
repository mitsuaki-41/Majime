"""Exercise PSP WAV loading against editable and malformed files on the host."""
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import wave


class AudioFileTests(unittest.TestCase):
    def test_external_theme(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            for name, rate, data in (
                ("move", 44100, struct.pack("<3h", 1234, -3210, 42)),
                ("back", 48000, bytes(16)),
                ("flip", 44100, bytes(44102)),
                ("saved", 44100, bytes(64)),
            ):
                with wave.open(str(root / f"{name}.wav"), "wb") as wav:
                    wav.setparams((1, 2, rate, 0, "NONE", "not compressed"))
                    wav.writeframes(data)
            # An editor may add odd-sized, padded metadata chunks.
            path = root / "move.wav"
            raw = path.read_bytes()
            extra = b"JUNK" + struct.pack("<I", 3) + b"abc\x00"
            path.write_bytes(b"RIFF" + struct.pack("<I", len(raw) + len(extra) - 8) +
                             raw[8:12] + extra + raw[12:])
            path = root / "saved.wav"
            path.write_bytes(path.read_bytes()[:-2])
            subprocess.run(["./build/test_audio", folder], check=True)


if __name__ == "__main__":
    unittest.main()
