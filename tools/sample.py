"""Build the English sample deck from the local questions and CC0 images."""
import argparse
from collections import defaultdict
from contextlib import closing
import csv
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
from tempfile import TemporaryDirectory


ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "assets/sample"
PARENT = "Majime Sample"
PER_TOPIC = 12


def read_cards():
    topics = defaultdict(list)
    with (ASSETS / "cards.tsv").open(encoding="utf-8", newline="") as f:
        for row in csv.DictReader(f, delimiter="\t"):
            if not all(row[key].strip() for key in ("topic", "question", "answer", "sources")):
                raise ValueError(f"Incomplete sample card: {row}")
            topics[PARENT + "::" + row["topic"]].append(row)
    if len(topics) != 9 or any(len(cards) != PER_TOPIC for cards in topics.values()):
        raise ValueError("Expected nine topics with twelve cards each")
    return topics


def build(folder, importer, topics):
    source = folder / "sample.tsv"
    with source.open("w", encoding="utf-8", newline="") as f:
        writer = csv.writer(f, delimiter="\t")
        # Interleave IDs so studying the parent visits each topic in turn.
        for group in zip(*topics.values()):
            for deck, card in zip(topics, group):
                front = card["question"]
                name = card["image"]
                if name:
                    if Path(name).name != name or not card["credit"]:
                        raise ValueError(f"Invalid image or missing credit: {name}")
                    shutil.copyfile(ASSETS / "images" / name, folder / name)
                    front = f'<img src="{name}">' + front
                writer.writerow((front, card["answer"], deck))
    target = folder / "Sample.db"
    subprocess.run([sys.executable, importer, source, target], check=True)
    with closing(sqlite3.connect(target)) as db, db:
        # All examples are available on day one, even when studying a single topic.
        db.execute("INSERT INTO deck_limits SELECT id, CASE WHEN name=? THEN ? ELSE ? END "
                   "FROM decks", (PARENT, len(topics) * PER_TOPIC, PER_TOPIC))
        if db.execute("PRAGMA foreign_key_check").fetchone():
            raise ValueError("Invalid sample database")
    target.replace(ROOT / "build/Sample.db")


def check_output(output, topics):
    if any(output.with_name(output.name + suffix).exists()
           for suffix in ("-answers", "-wal", "-shm", "-journal")):
        raise SystemExit("Refusing to replace a database with pending files")
    if output.exists():
        with closing(sqlite3.connect(output.as_uri() + "?mode=ro", uri=True)) as db:
            names = {name for name, in db.execute("SELECT name FROM decks")}
            if names not in ({PARENT}, {PARENT, *topics}):
                raise SystemExit("Refusing to replace an unrelated deck")
            if db.execute("SELECT 1 FROM reviews LIMIT 1").fetchone() or db.execute(
                    "SELECT 1 FROM card_state WHERE state<>0 OR revision<>0 LIMIT 1").fetchone():
                raise SystemExit("Refusing to replace a sample with learning history")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--importer", type=Path, default=ROOT.parent / "majime-import/majime-import",
                        help="path to majime-import from the importer release or checkout")
    args = parser.parse_args()
    if not args.importer.is_file():
        parser.error("set --importer to the path of majime-import")
    output = ROOT / "build/Sample.db"
    output.parent.mkdir(exist_ok=True)
    topics = read_cards()
    check_output(output, topics)
    with TemporaryDirectory(dir=output.parent) as tmp:
        build(Path(tmp), args.importer, topics)
