"""Run a standalone importer and check its DB against the PSP reader."""
from pathlib import Path
import sqlite3
import subprocess
import sys
from tempfile import TemporaryDirectory


def schema(db):
    return db.execute("SELECT type, name, sql FROM sqlite_master ORDER BY type, name").fetchall()


with TemporaryDirectory() as tmp:
    source = Path(tmp) / "words.csv"
    target = source.with_suffix(".db")
    source.write_text("front,back,deck\nmorning,朝,English\nevening,夕方,English\n", encoding="utf-8")
    subprocess.run([sys.executable, sys.argv[1], source, target], check=True)
    expected = sqlite3.connect(":memory:")
    expected.executescript(Path("tools/schema.sql").read_text())
    actual = sqlite3.connect(target)
    assert actual.execute("PRAGMA user_version").fetchone() == (2,)
    assert schema(actual) == schema(expected), "Check the PSP test schema against majime-import"
    actual.close()
    expected.close()
    subprocess.run(["./build/test_compat", target], check=True)
