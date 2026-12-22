"""Check raw PPSSPP frame captures at 24 frames per menu input, after idle startup."""
import argparse
from hashlib import sha256
from itertools import groupby
from pathlib import Path


def check(prefix, first, step):
    # Down, Circle, Down, Cross, Up, Circle, Circle, Cross, Cross.
    sequence = ["home", "settings", "options", "theme", "settings",
                "home", "decks", "detail", "decks", "home"]
    scenes = {}
    previous = None
    for i, scene in enumerate(sequence):
        start = first + i * step
        frames = [sha256(Path(f"{prefix}{n:03d}.ppm").read_bytes()).digest()
                  for n in range(start, start + step)]
        current = scenes.setdefault(scene, frames[-1])
        changes = [key for key, _ in groupby(frames)]
        assert changes in ([current], [previous, current]), (scene, start, len(changes))
        previous = current
    assert len(set(scenes.values())) == 6


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix")
    parser.add_argument("--first", type=int, default=24)
    parser.add_argument("--step", type=int, default=24)
    args = parser.parse_args()
    check(args.prefix, args.first, args.step)
