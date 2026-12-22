"""Assemble the object files and matching LGPL source for the PSP release."""
import hashlib
import os
from pathlib import Path
import tarfile

PTHREAD = "47a5f4d2504810f5f61750e06abcc0e5c28b7962"
SOURCE_SHA256 = "5c2b315acdbea4cf262227b2ae9bb0ff38bf163b28baff6e8407a3d1613cea6f"
LIBRARIES = ("sqlite3", "harfbuzz", "freetype", "png", "z", "bz2")


def build_relink_kit(target, notices):
    sdk = Path(os.environ["PSPDEV"])
    if f"pthread-embedded {PTHREAD} " not in (sdk / "build.txt").read_text():
        raise ValueError("PSPDEV pthread-embedded changed. Update the corresponding source.")
    source = Path(f"vendor/pthread-embedded-{PTHREAD}.tar.gz")
    if hashlib.sha256(source.read_bytes()).hexdigest() != SOURCE_SHA256:
        raise ValueError(f"Unexpected pthread-embedded archive: {source}")

    # Include only the inputs to this EBOOT, never unrelated host/test objects.
    inputs = Path("build/relink-inputs.mk")
    fields = dict(line.split(" = ", 1) for line in inputs.read_text().splitlines())
    objects = fields["OBJS"].split()
    with tarfile.open(target, "w:xz") as kit:
        kit.add("tools/relink.mk", "relink/Makefile")
        kit.add(inputs, "relink/relink-inputs.mk")
        kit.add("build/ICON0.PNG", "relink/ICON0.PNG")
        for name in [*objects, "PARAM.SFO"]:
            kit.add(Path("build") / name, "relink/" + name)
        for name in LIBRARIES:
            lib = f"lib{name}.a"
            # libpng.a is a symlink in PSPDEV. Store the actual archive.
            kit.add((sdk / "psp/lib" / lib).resolve(), "relink/lib/" + lib)
        for name, path in notices.items():
            kit.add(path, "relink/licenses/" + name)
        with tarfile.open(source, "r:gz") as upstream:
            for member in upstream:
                if member.isfile():
                    data = upstream.extractfile(member)
                    member.name = "relink/pthread-embedded/" + member.name.split("/", 1)[1]
                    kit.addfile(member, data)
