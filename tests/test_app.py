"""Run the host app with the current distribution and isolated settings fixtures."""
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory


PALETTE = """background = #110022
panel = #332244
accent = #FFCC88
text = #FFEEFF
selected = #221133
activity0 = #554466
activity1 = #884477
activity2 = #CC6688
activity3 = #FF9988
activity4 = #FFDD99
"""


def main():
    with TemporaryDirectory() as tmp:
        packaged = Path(tmp, "packaged")
        packaged.mkdir()
        names = []
        for path in Path("assets/theme").glob("*.theme"):
            if path.is_file() and not path.name.startswith(".") and path.stem.lower() != "majime":
                shutil.copyfile(path, packaged / path.name)
                names.append(path.stem)

        # Keep legacy names available even when the distribution changes.
        # Nihil and Zebra put myTheme and Nifty away from the end of the list.
        presets = Path(tmp, "presets")
        presets.mkdir()
        for name in ("Dark", "Light", "Anki", "Ambience", "Hal", "Nifty", "myTheme", "Nihil", "Zebra"):
            (presets / f"{name}.theme").write_text(PALETTE, encoding="ascii")
        subprocess.run(["./build/test_app", tmp, *sorted(names, key=str.lower)], check=True)


if __name__ == "__main__":
    main()
