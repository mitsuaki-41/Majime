"""Verify the MJF3 files distributed with the PSP binary, without Pillow."""
from pathlib import Path
import struct
import unittest


FONT = Path(__file__).resolve().parents[1] / "assets/font"


class TestFonts(unittest.TestCase):
    def test_assets(self):
        coverage = bytearray(65536)
        base = set()
        for name, flag, sample in (("base", 0, "0AéΩЖ"), ("jp", 1, "日本語あア"),
                                   ("kr", 2, "한글"), ("sc", 4, "简体"), ("tc", 8, "繁體")):
            with self.subTest(name=name):
                data = (FONT / (name + ".mjf")).read_bytes()
                magic, language, count = struct.unpack_from("<4sHH", data)
                self.assertEqual((magic, language), (b"MJF3", flag))
                self.assertEqual(len(data), 8 + 260 * count)
                end = 8 + 4 * count
                entries = list(struct.iter_unpack("<HBb", data[8:end]))
                codes = [entry[0] for entry in entries]
                self.assertEqual(codes, sorted(set(codes)))
                self.assertTrue(base.isdisjoint(codes))
                if not flag:
                    base.update(codes)
                    self.assertEqual(codes[0], 0)
                    sample += chr(0)
                for code in codes:
                    coverage[code] |= flag
                for char in sample:
                    i = codes.index(ord(char))
                    self.assertGreater(entries[i][1], 0)
                    start = end + 256 * i
                    tile = data[start:start + 256]
                    self.assertTrue(any(value % 17 != 0 for value in tile), char)
        self.assertEqual(coverage, (FONT / "coverage.bin").read_bytes())


if __name__ == "__main__":
    unittest.main()
