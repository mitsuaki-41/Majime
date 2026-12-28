"""Verify the distribution itself, including a standalone LGPL relink."""
import csv
from io import BytesIO
from pathlib import Path
import re
import sqlite3
import struct
import subprocess
import wave
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile


VERSION = Path("VERSION").read_text().strip()
APP = "Majime/"
NOTICES = APP + "font/licenses/"


def sample_text(text):
    """Compare source and rendered answers without depending on media IDs or dimensions."""
    text = text.replace("<br>", "\n")
    text = re.sub(r"\\\(.*?\\\)", "\n[math]\n", text)
    text = re.sub(r"\x1e\d+:\d+:\d+", "[math]", text)
    return re.sub(r"\x1f\d+", "[image]", text).strip("\n")


class PackageTests(unittest.TestCase):
    def test_layout(self):
        with ZipFile(f"build/Majime-v{VERSION}.zip") as archive:
            self.assertEqual({name.split("/")[0] for name in archive.namelist()}, {"Majime"})
            self.assertEqual(archive.read(APP + "EBOOT.PBP"), Path("build/EBOOT.PBP").read_bytes())

    def test_graphics_assets(self):
        with ZipFile(f"build/Majime-v{VERSION}.zip") as archive:
            for name in ("jp", "kr", "sc", "tc", "extra"):
                data = archive.read(APP + f"font/{name}.mjf")
                self.assertEqual(data[:4], b"MJF3")
                self.assertEqual(data, Path("assets/font", name + ".mjf").read_bytes())

    def test_sample(self):
        assets = Path("assets/sample")
        with ZipFile(f"build/Majime-v{VERSION}.zip") as archive, TemporaryDirectory() as tmp:
            self.assertEqual(archive.read(APP + "Sample-sources.tsv"), (assets / "cards.tsv").read_bytes())
            with (assets / "cards.tsv").open(encoding="utf-8", newline="") as f:
                rows = list(csv.DictReader(f, delimiter="\t"))
            self.assertEqual(len({r["question"] for r in rows}), 108)
            topics = {r["topic"] for r in rows}
            self.assertEqual(len(topics), 9)
            images = {r["image"] for r in rows if r["image"]}
            self.assertEqual(images, {p.name for p in (assets / "images").glob("*.jpg")})
            self.assertTrue(images)
            for row in rows:
                self.assertTrue(row["sources"].startswith("https://"))
                if row["image"]:
                    self.assertTrue(row["credit"])
            db = sqlite3.connect(archive.extract(APP + "db/Sample.db", tmp))
            try:
                self.assertEqual(db.execute("PRAGMA user_version").fetchone(), (2,))
                self.assertEqual(db.execute("PRAGMA integrity_check").fetchone(), ("ok",))
                self.assertIsNone(db.execute("SELECT 1 FROM reviews").fetchone())
                self.assertIsNone(db.execute("SELECT 1 FROM card_state WHERE state<>0 OR due<>0").fetchone())
                counts = db.execute(
                    "SELECT d.name,l.new_limit,count(s.id) FROM decks d "
                    "JOIN deck_limits l ON d.id=l.deck JOIN tree t ON d.id=t.parent "
                    "JOIN card_state s ON s.deck=t.child GROUP BY d.id").fetchall()
                self.assertCountEqual(counts, [("Majime Sample", 108, 108)] +
                                      [("Majime Sample::" + t, 12, 12) for t in topics])
                expected = []
                for row in rows:
                    front = ("[image]\n" if row["image"] else "") + row["question"]
                    expected.append(("Majime Sample::" + row["topic"], sample_text(front),
                                     sample_text(row["answer"])))
                cards = db.execute("SELECT d.name,c.front,c.back FROM cards c "
                                   "JOIN card_state s ON c.id=s.id JOIN decks d ON d.id=s.deck")
                actual = [(name, sample_text(front), sample_text(back)) for name, front, back in cards]
                self.assertCountEqual(actual, expected)
                media = dict(db.execute("SELECT kind,count(*) FROM media GROUP BY kind"))
                self.assertEqual(media["rgba4444"], len(images))
                self.assertEqual(media["math8"], 26)
            finally:
                db.close()

    def test_xmb_icon(self):
        with ZipFile(f"build/Majime-v{VERSION}.zip") as archive:
            pbp = archive.read(APP + "EBOOT.PBP")
        self.assertEqual(pbp[:4], b"\0PBP")
        start, end = struct.unpack_from("<II", pbp, 12)
        icon = pbp[start:end]
        self.assertEqual(icon, Path("build/ICON0.PNG").read_bytes())
        self.assertEqual(icon[:16], b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR")
        # 144 x 80, 8 bits per channel, RGB, non-interlaced.
        self.assertEqual(struct.unpack_from(">IIBBBBB", icon, 16), (144, 80, 8, 2, 0, 0, 0))

    def test_licenses(self):
        with ZipFile(f"build/Majime-v{VERSION}.zip") as archive:
            self.assertIsNone(archive.testzip())
            notice = archive.read(APP + "NOTICE.txt")
            self.assertIn(b"pthread-embedded", notice)
            self.assertIn(b"GNU LGPL 2.1", notice)
            self.assertNotIn(APP + "font/OFL.txt", archive.namelist())
            for name in ("LICENSE", "THIRD_PARTY_NOTICES.md"):
                self.assertEqual(archive.read(NOTICES + name), Path(name).read_bytes())
            for name in ("LICENSE", "NOTICE"):
                path = Path("vendor/sheenbidi") / name
                self.assertEqual(archive.read(NOTICES + "SheenBidi-" + name), path.read_bytes())
            for path in Path("assets/font/licenses").iterdir():
                if path.is_file() and not path.name.startswith("."):
                    self.assertEqual(archive.read(NOTICES + path.name), path.read_bytes())
            self.assertEqual(archive.read(NOTICES + "minimp3-LICENSE"),
                             Path("vendor/minimp3/LICENSE").read_bytes())
            self.assertIn(b"Reserved Font Name", archive.read(NOTICES + "OFL.txt"))
            self.assertIn(b"GNU LESSER", archive.read(NOTICES + "pthread-embedded-COPYING.LIB"))
            self.assertIn(b"binary form", archive.read(NOTICES + "PSPSDK-LICENSE"))

    def test_themes(self):
        names = {p.stem for p in Path("assets/theme").glob("*.theme")
                 if p.is_file() and not p.name.startswith(".") and p.stem.lower() != "majime"}
        with ZipFile(f"build/Majime-v{VERSION}.zip") as archive:
            expected = {APP + f"theme/{name}.theme" for name in names}
            self.assertEqual({n for n in archive.namelist() if n.endswith(".theme")}, expected)
            for name in names:
                path = f"theme/{name}.theme"
                self.assertEqual(archive.read(APP + path), Path("assets", path).read_bytes())

    def test_sfx(self):
        names = ("Pixel", "Arcade", "Glyphtone", "Chemical")
        actions = ("move", "open", "back", "flip", "saved")
        with ZipFile(f"build/Majime-v{VERSION}.zip") as archive:
            expected = {f"{APP}sfx-theme/{name}/{action}.wav" for name in names for action in actions}
            self.assertEqual({n for n in archive.namelist() if n.endswith(".wav")}, expected)
            binary = archive.read(APP + "EBOOT.PBP")
            for path in expected:
                with wave.open(BytesIO(archive.read(path))) as wav:
                    self.assertEqual((wav.getnchannels(), wav.getsampwidth(), wav.getframerate()),
                                     (1, 2, 44100))
                    self.assertTrue(0 < wav.getnframes() <= 22050)
                    self.assertNotIn(wav.readframes(wav.getnframes()), binary, path)

    def test_relink(self):
        with ZipFile(f"build/Majime-v{VERSION}.zip") as archive, TemporaryDirectory() as tmp:
            kit = archive.extract(NOTICES + "relink.tar.xz", tmp)
            subprocess.run(["tar", "-xJf", kit], cwd=tmp, check=True)
            root = Path(tmp) / "relink"
            subprocess.run(["make", "-s"], cwd=root, check=True)
            original = archive.read(APP + "EBOOT.PBP")
            self.assertTrue((root / "EBOOT.PBP").read_bytes() == original, "Relinked EBOOT differs")
            # A change to the extracted library must reach the new executable.
            source = root / "pthread-embedded/pthread_init.c"
            marker = "majime-relink-test"
            code = source.read_text().replace(
                "int pthread_init(void)\n{",
                'int pthread_init(void)\n{\n  static volatile char tag[] = "' + marker + '";\n  (void)tag[0];',
            )
            source.write_text(code)
            subprocess.run(["make", "-s"], cwd=root, check=True)
            self.assertFalse(marker.encode() in original)
            self.assertTrue(marker.encode() in (root / "EBOOT.PBP").read_bytes())


if __name__ == "__main__":
    unittest.main()
