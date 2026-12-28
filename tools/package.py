"""Package the PSP application with its sample deck and relinking kit."""
from pathlib import Path
import sqlite3
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile

from relink import build_relink_kit
import sfx


VERSION = Path("VERSION").read_text().strip()


def psp_notices():
    names = (
        "Credits.txt", "OFL.txt", "STIX-OFL.txt", "PSPSDK-LICENSE", "newlib-COPYING.NEWLIB",
        "Unicode-LICENSE", "freetype2-FTL.TXT", "freetype2-extra.txt",
        "harfbuzz-COPYING", "harfbuzz-ms-use-COPYING", "libpng-LICENSE",
        "bzip2-COPYING", "zlib-README", "pthread-embedded-COPYING.LIB",
        "pthread-embedded-COPYING.vita",
    )
    notices = {name: Path("assets/font/licenses") / name for name in names}
    notices["minimp3-LICENSE"] = Path("vendor/minimp3/LICENSE")
    for name in ("LICENSE", "NOTICE"):
        notices["SheenBidi-" + name] = Path("vendor/sheenbidi") / name
    for name in ("LICENSE", "THIRD_PARTY_NOTICES.md"):
        notices[name] = Path(name)
    for path in notices.values():
        if not path.read_bytes().strip():
            raise ValueError(f"Empty notice: {path}")
    return notices


def package_psp(sample):
    target = Path(f"build/Majime-v{VERSION}.zip")
    notices = psp_notices()
    root = "Majime/"
    with TemporaryDirectory(dir="build") as tmp:
        kit = Path(tmp) / "relink.tar.xz"
        build_relink_kit(kit, notices)
        with ZipFile(target, "w", ZIP_DEFLATED) as archive:
            archive.write("build/EBOOT.PBP", root + "EBOOT.PBP")
            archive.writestr(root + "NOTICE.txt", (
                "Majime uses pthread-embedded. The library and its use are covered by GNU LGPL 2.1.\n"
                "See font/licenses/pthread-embedded-COPYING.LIB for the license.\n"
                "See font/licenses/THIRD_PARTY_NOTICES.md for credits and relinking instructions.\n"
            ))
            for name in ("jp.mjf", "kr.mjf", "sc.mjf", "tc.mjf", "extra.mjf",
                         "IBMPlexSansHebrew-Medium.ttf", "IBMPlexSansDevanagari-Medium.ttf",
                         "IBMPlexSansArabic-Medium.ttf"):
                archive.write(Path("assets/font") / name, root + "font/" + name)
            for name, path in notices.items():
                archive.write(path, root + "font/licenses/" + name)
            archive.write(kit, root + "font/licenses/" + kit.name, ZIP_STORED)
            for path in sorted(Path("assets/theme").glob("*.theme")):
                if path.is_file() and not path.name.startswith(".") and path.stem.lower() != "majime":
                    archive.write(path, root + "theme/" + path.name)
            archive.write("assets/sfx/README.txt", root + "sfx-theme/README.txt")
            for name in sfx.SETS:
                for action in sfx.ACTIONS:
                    filename = f"sfx-theme/{name.capitalize()}/{action}.wav"
                    archive.write(Path("build") / filename, root + filename)
            archive.write(sample, root + "db/Sample.db")
            archive.write("assets/sample/cards.tsv", root + "Sample-sources.tsv")
    print(target)


if __name__ == "__main__":
    sample = Path("assets/sample/Sample.db")
    db = sqlite3.connect(f"{sample.resolve().as_uri()}?mode=ro", uri=True)
    try:
        if db.execute("SELECT 1 FROM reviews LIMIT 1").fetchone():
            raise ValueError("Sample.db contains learning history")
    finally:
        db.close()
    package_psp(sample)
