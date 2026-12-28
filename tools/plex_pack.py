"""Build Majime raster fonts from IBM Plex Sans Medium and STIX Two Math."""
import argparse
from pathlib import Path
import struct
import subprocess

from PIL import Image, ImageFont

# Bit order must match font.h. The base face is always present.
FACES = ("", "JP", "KR", "SC", "TC")
SIZE = 13
EXTRA = "ɝɫʧʤʱ‛⁺⁻⁼⁽⁾₊₋₌₍₎ℝℤℕℚℂ⋅⟨⟩⟶⟵⟷⟹⟺☐☑☒"


def charset(path):
    data = subprocess.check_output(["fc-query", "--format", "%{charset}", path])
    for token in data.split():
        ends = token.split(b"-")
        for cp in range(int(ends[0], 16), min(0xffff, int(ends[-1], 16)) + 1):
            if cp >= 32 and not 0xe000 <= cp <= 0xf8ff:
                yield cp


def reversed_double_quote():
    # Hand-drawn U+201F at 13 px. Each stroke tapers to the lower right.
    # Keep the same top row and advance as Plex's other double quotes.
    stroke = (
        (216, 168,   0),
        (248, 176,   0),
        ( 76, 220,   0),
        (  0,  96, 168),
    )
    tile = bytearray(256)
    for y, row in enumerate(stroke, start=2):
        tile[16 * y:16 * y + 6] = bytes(row) * 2
    return struct.pack("<HBb", 0x201F, 7, 1), tile


def glyph(font, cp):
    char = chr(cp)
    advance = round(font.getlength(char))
    mask, (x, y) = font.getmask2(char, mode="L", anchor="ls")
    box = mask.getbbox()
    tile = bytearray(256)
    bearing = 0
    if box:
        left, top, right, bottom = box
        bearing = x + left
        width, height = right - left, bottom - top
        # A few composite units and multiple-em dashes exceed one tile.
        # Fit those horizontally at generation time, retaining the original height.
        if width > 16:
            ink = Image.frombytes("L", mask.size, bytes(mask)).crop(box)
            mask = ink.resize((16, height), Image.Resampling.LANCZOS)
            left = top = 0
            width = advance = 16
            bearing = 0
        # A common baseline keeps kana, Han and Latin aligned. Move only
        # accents that would extend outside the cell into the available space.
        row = max(0, min(12 + y + box[1], 16 - height))
        for j in range(min(height, 16)):
            for i in range(width):
                tile[(row + j) * 16 + i] = mask.getpixel((i + left, j + top))
    return struct.pack("<HBb", cp, advance, bearing), tile


def build(source, output):
    output.mkdir(exist_ok=True, parents=True)
    coverage = bytearray(65536)
    base = set()
    jp = ImageFont.truetype(source / "IBMPlexSansJP-Medium.ttf", SIZE,
                            layout_engine=ImageFont.Layout.BASIC)
    for i, tag in enumerate((*FACES, "extra")):
        if tag == "extra":
            path = source / "STIXTwoMath-Regular.ttf"
            codes = set(map(ord, EXTRA))
            if not codes.issubset(charset(path)) or any(cp in base or coverage[cp] for cp in codes):
                raise ValueError("Extra glyphs must exist in STIX and be absent from Plex")
        else:
            path = source / f"IBMPlexSans{tag}-Medium.ttf"
            codes = set(charset(path)) - base
        font = ImageFont.truetype(path, SIZE, layout_engine=ImageFont.Layout.BASIC)
        if not i:
            codes.add(0x201F)
            base = codes
            codes.add(0)  # Missing glyph, always available even without language packs.
        flag = (1 << i) >> 1
        metrics, pixels = bytearray(), bytearray()
        for cp in sorted(codes):
            coverage[cp] |= flag
            if cp == 0:
                entry, tile = glyph(jp, ord("□"))
                entry = bytes(2) + entry[2:]
            elif cp == 0x201F:
                entry, tile = reversed_double_quote()
            else:
                entry, tile = glyph(font, cp)
            metrics.extend(entry)
            pixels.extend(tile)
        name = tag.lower() or "base"
        header = struct.pack("<4sHH", b"MJF3", flag, len(codes))
        (output / (name + ".mjf")).write_bytes(header + metrics + pixels)
        print(name, len(codes), flush=True)
    (output / "coverage.bin").write_bytes(coverage)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    build(args.source, args.output)
