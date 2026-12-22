"""Build the Majime 13px raster fonts from IBM Plex Sans Medium static TTFs."""
import argparse
from pathlib import Path
import struct
import subprocess

from PIL import Image, ImageFont

# Bit order must match font.h. The base face is always present.
FACES = ("", "JP", "KR", "SC", "TC")
SIZE = 13


def charset(path):
    data = subprocess.check_output(["fc-query", "--format", "%{charset}", path])
    for token in data.split():
        ends = token.split(b"-")
        for cp in range(int(ends[0], 16), min(0xffff, int(ends[-1], 16)) + 1):
            if cp >= 32 and not 0xe000 <= cp <= 0xf8ff:
                yield cp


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
        # Fit those horizontally at generation time, retaining the 13px height.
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
    for i, tag in enumerate(FACES):
        path = source / f"IBMPlexSans{tag}-Medium.ttf"
        font = ImageFont.truetype(path, SIZE, layout_engine=ImageFont.Layout.BASIC)
        codes = set(charset(path)) - base
        if not i:
            base = codes
            codes.add(0)  # Missing glyph, always available even without language packs.
        flag = (1 << i) >> 1
        metrics, pixels = bytearray(), bytearray()
        for cp in sorted(codes):
            coverage[cp] |= flag
            if cp == 0:
                entry, tile = glyph(jp, ord("□"))
                entry = bytes(2) + entry[2:]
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
