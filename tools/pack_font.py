# SPDX-License-Identifier: MIT
"""Generate the immutable native UI font tables from Inter Regular."""

import argparse
import hashlib
import unicodedata
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import TextIO

try:
    from PIL import ImageFont, __version__ as pillow_version
except ModuleNotFoundError as error:
    raise SystemExit(
        "Install Pillow in osdev using tools/requirements-font.txt"
    ) from error

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets/fonts/inter/Inter-Regular.ttf"
SOURCE_SHA256 = (
    "40d692fce188e4471e2b3cba937be967878f631ad3ebbbdcd587687c7ebe0c82"
)
PILLOW = "12.3.0"
FACES = (("caption", 11), ("ui", 15), ("heading", 22), ("display", 32))
SCALES = (100, 125, 150, 175, 200)
CODEPOINTS = (*range(32, 127), *range(160, 256), 0x2026, 0xFFFD)


def raster_face(size: int):
    if pillow_version != PILLOW:
        raise ValueError(f"Install Pillow {PILLOW} using requirements-font.txt")
    if hashlib.sha256(SOURCE.read_bytes()).hexdigest() != SOURCE_SHA256:
        raise ValueError("Inter Regular SHA-256 differs from the pinned source")
    face = ImageFont.truetype(
        str(SOURCE), size, layout_engine=ImageFont.Layout.BASIC,
    )
    pixels = bytearray()
    rows = []
    for codepoint in CODEPOINTS:
        character = chr(codepoint)
        mask, (left, top) = face.getmask2(character, mode="L", anchor="ls")
        width, height = mask.size
        advance = round(face.getlength(character) * 64)
        if not (
            -128 <= left <= 127 and -128 <= top <= 127
            and 0 <= width <= 255 and 0 <= height <= 255
            and 0 < advance <= 65535
        ):
            raise ValueError(f"Invalid metrics for U+{codepoint:04X}")
        rows.append((codepoint, len(pixels), advance, left, top, width, height))
        pixels.extend(bytes(mask))
    return rows, pixels


def compositions():
    for codepoint in range(160, 256):
        pair = unicodedata.normalize("NFD", chr(codepoint))
        if (
            len(pair) == 2 and 32 <= ord(pair[0]) < 127
            and unicodedata.combining(pair[1])
        ):
            yield ord(pair[0]), ord(pair[1]), codepoint


def write_font(output: Path) -> None:
    output = output.resolve()
    if not output.is_relative_to(ROOT / "build") or output.suffix != ".inc":
        raise ValueError("The font tables must be an .inc file under build/")
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output.parent) as folder:
        temporary = Path(folder) / output.name
        with temporary.open("w", encoding="ascii", newline="\n") as file:
            emit_font(file)
        temporary.replace(output)
    print(f"Inter Latin atlas generated: {output}")


def emit_font(file: TextIO) -> None:
    file.write(
        "/* Generated from Inter Regular 4.1 by tools/pack_font.py. */\n"
        "/* The Inter Project Authors, SIL OFL 1.1. See FONTOFL.TXT. */\n"
    )
    for name, units in FACES:
        for scale in SCALES:
            emit_face(file, f"{name}_{scale}", (units * scale + 50) // 100)
        file.write(f"static const FontFace k_{name}_faces[] = {{\n")
        for scale in SCALES:
            stem = f"k_{name}_{scale}"
            file.write(
                f"  {{{stem}_glyphs, {stem}_pixels, "
                f"sizeof {stem}_glyphs / sizeof {stem}_glyphs[0]}},\n"
            )
        file.write("};\n")
    file.write("static const LatinComposition k_latin[] = {\n")
    for base, mark, result in compositions():
        file.write(
            f"  {{0x{base:04x}U, 0x{mark:04x}U, 0x{result:04x}U}},\n"
        )
    file.write("};\n")


def emit_face(file: TextIO, name: str, size: int) -> None:
    rows, pixels = raster_face(size)
    file.write(f"static const FontGlyph k_{name}_glyphs[] = {{\n")
    for codepoint, *fields in rows:
        metrics = ", ".join(map(str, fields))
        file.write(f"  {{0x{codepoint:04x}U, {metrics}}},\n")
    file.write("};\n")
    file.write(f"static const uint8_t k_{name}_pixels[] = {{\n")
    for offset in range(0, len(pixels), 20):
        row = ", ".join(map(str, pixels[offset : offset + 20]))
        file.write(f"  {row},\n")
    file.write("};\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        write_font(args.output)
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")
