"""Emit native-size T8 textures for the About logo and footer icons."""
from functools import lru_cache
from pathlib import Path
import struct
import subprocess
import sys


# Each fill meets the dark outline. Match antialiased edges along the
# same four gradients that theme_about_palette() draws in theme colors.
OUTLINE = (43, 43, 43, 255)
FILLS = ((0, 0, 0, 0), (245, 245, 245, 255), (68, 129, 194, 255), (241, 201, 70, 255))


@lru_cache(maxsize=1024)
def about_index(pixel):
    r, g, b, a = pixel
    # Premultiply to ignore hidden RGB in transparent pixels.
    sample = (r * a / 255, g * a / 255, b * a / 255, a)
    delta = [value - base for value, base in zip(sample, OUTLINE)]
    best = float("inf")
    for ramp, fill in enumerate(FILLS):
        axis = [value - base for value, base in zip(fill, OUTLINE)]
        scale = sum(x * y for x, y in zip(delta, axis)) / sum(y * y for y in axis)
        step = max(0, min(63, round(scale * 63)))
        error = sum((x - y * step / 63) ** 2 for x, y in zip(delta, axis))
        if error < best:
            best = error
            index = ramp * 64 + step
    return index


def texture(path):
    with path.open("rb") as source:
        header = source.read(24)
    if len(header) != 24 or header[:8] != b"\x89PNG\r\n\x1a\n" or header[12:16] != b"IHDR":
        raise ValueError(f"{path}: invalid PNG")
    width, height = struct.unpack(">II", header[16:])
    max_w, max_h = (448, 124) if path.stem == "about" else (13, 13)
    if not (1 <= width <= max_w and 1 <= height <= max_h):
        raise ValueError(f"{path}: expected at most {max_w}x{max_h} pixels, got {width}x{height}")
    pixels = subprocess.check_output([
        "ffmpeg", "-nostdin", "-v", "error", "-f", "image2", "-pattern_type", "none",
        "-i", str(path), "-frames:v", "1", "-threads", "1", "-pix_fmt", "rgba",
        "-f", "rawvideo", "pipe:1"])
    if len(pixels) != width * height * 4:
        raise ValueError(f"{path}: failed to decode all pixels")

    # The GE needs power-of-two textures and a T8 row stride divisible by 16.
    stride = max(16, 1 << (width - 1).bit_length())
    rows = 1 << (height - 1).bit_length()
    name = path.stem
    if name == "about":
        data = bytes(about_index(rgba) for rgba in struct.iter_unpack("4B", pixels))
    else:
        data = pixels[3::4]
    print(f"static const unsigned char {name}_pixels[{rows}][{stride}] "
          "__attribute__((aligned(64))) = {")
    for start in range(0, len(data), width):
        row = data[start:start + width]
        print("    { " + ", ".join(str(a) for a in row) + " },")
    print("};")
    print(f"static const BitmapIcon icon_{name} = "
          f"{{ {width}, {height}, {stride}, {rows}, {name}_pixels }};")


if __name__ == "__main__":
    try:
        for filename in sys.argv[1:]:
            texture(Path(filename))
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        sys.exit(f"ui_icons: {error}")
