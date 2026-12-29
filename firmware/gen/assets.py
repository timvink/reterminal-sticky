# /// script
# requires-python = ">=3.12"
# dependencies = ["pillow==13.0.0"]
#
# [tool.uv]
# exclude-newer = "24 hours"
# ///
"""Convert assets/ and the Nunito font into the firmware's image and font data.

Writes OUT/assets.bin (pixels, masks and glyph bitmaps, embedded in the app) and OUT/assets.cpp (the tables that point
into it; declared in main/assets.h). Images are looked up by path at run time ("weather/zon",
"pokemon/beer/zomer"), so the characters are whatever folders exist under assets/pokemon/.

Formats: sticky::Image and sticky::Glyph in components/logic/gfx.h. Text is rasterised 1 bit per pixel the way the
mockups render it (Pillow, fontmode "1"), at the sizes of docs/weer-layout.md.

Usage: uv run firmware/gen/assets.py ASSETS_DIR OUT_DIR CACHE_DIR
"""

import hashlib
import sys
import urllib.request
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

FONT_URL = (
    "https://raw.githubusercontent.com/google/fonts/"
    "d50d12f162efc7bde4ce60f64b03949c56c9f317/ofl/nunito/Nunito%5Bwght%5D.ttf"
)
FONT_SHA256 = "bb55a5ca5c2042335b3991af27c4d0705d0ef41cac6164ac737fd8f2a1e85207"

DIGITS = "0123456789"
TEXT = "".join(chr(c) for c in range(32, 127)) + "°…" + "".join(chr(c) for c in range(0xC0, 0x100) if c != 0xD7 and c != 0xF7)

# name: (size px, weight, characters), per docs/weer-layout.md
FONTS = {
    "clock": (128, 900, DIGITS + ":"),
    "temperature": (96, 900, DIGITS + "-°"),
    "black64": (64, 900, TEXT),  # the date in place of a hidden clock; the Agenda's day
    "black48": (48, 900, TEXT),  # menu labels
    "message": (40, 800, TEXT),
    "date": (36, 800, TEXT),
    "bold28": (28, 700, TEXT),  # Tekenen counter and prompt; Agenda titles
    "label26": (26, 800, TEXT),  # "nu", "straks"
    "label22": (22, 800, TEXT),  # clothing labels; the Agenda's week strip
}


def font_file(cache: Path) -> Path:
    path = cache / "Nunito.ttf"
    if not path.exists():
        cache.mkdir(parents=True, exist_ok=True)
        data = urllib.request.urlopen(FONT_URL, timeout=60).read()
        if hashlib.sha256(data).hexdigest() != FONT_SHA256:
            sys.exit("Nunito: SHA-256 mismatch")
        path.write_bytes(data)
    if hashlib.sha256(path.read_bytes()).hexdigest() != FONT_SHA256:
        sys.exit(f"{path}: SHA-256 mismatch")
    return path


def pack(bits: list[int], per_byte: int) -> bytes:
    """Rows are padded by the caller; packs values MSB first."""
    width = 8 // per_byte
    out = bytearray()
    for i in range(0, len(bits), per_byte):
        b = 0
        for v in bits[i : i + per_byte]:
            b = (b << width) | v
        out.append(b << (width * (per_byte - len(bits[i : i + per_byte]))))
    return bytes(out)


def image_data(path: Path) -> tuple[int, int, bytes, bytes | None]:
    im = Image.open(path).convert("LA")
    w, h = im.size
    grey, alpha = im.getchannel(0).load(), im.getchannel(1).load()
    px, mask, opaque = bytearray(), bytearray(), True
    for y in range(h):
        px += pack([min(3, grey[x, y] // 85) for x in range(w)], 4)
        row = [1 if alpha[x, y] >= 128 else 0 for x in range(w)]
        opaque &= all(row)
        mask += pack(row, 8)
    return w, h, bytes(px), None if opaque else bytes(mask)


def glyphs(ttf: Path, size: int, weight: int, chars: str):
    font = ImageFont.truetype(str(ttf), size)
    font.set_variation_by_axes([weight])
    for ch in sorted(set(chars)):
        canvas = Image.new("1", (size * 3, size * 3), 0)
        draw = ImageDraw.Draw(canvas)
        draw.fontmode = "1"
        ox, oy = size, size * 2  # pen position on the baseline
        draw.text((ox, oy), ch, font=font, fill=1, anchor="ls")
        box = canvas.getbbox()
        advance = round(font.getlength(ch))
        if box is None:  # space
            yield ord(ch), 0, 0, 0, 0, advance, b""
            continue
        x0, y0, x1, y1 = box
        crop = canvas.crop(box).load()
        bits = bytearray()
        for y in range(y1 - y0):
            bits += pack([1 if crop[x, y] else 0 for x in range(x1 - x0)], 8)
        yield ord(ch), x1 - x0, y1 - y0, x0 - ox, y0 - oy, advance, bytes(bits)


def main() -> None:
    assets, out, cache = (Path(a) for a in sys.argv[1:4])
    blob = bytearray()

    def add(data: bytes) -> int:
        while len(blob) % 4:
            blob.append(0)
        offset = len(blob)
        blob.extend(data)
        return offset

    images = []
    for path in sorted(assets.rglob("*.png")):
        w, h, px, mask = image_data(path)
        name = path.relative_to(assets).with_suffix("").as_posix()
        images.append((name, w, h, add(px), None if mask is None else add(mask)))
    characters = sorted(p.name for p in (assets / "pokemon").iterdir() if p.is_dir())

    ttf = font_file(cache)
    font_src = []
    for name, (size, weight, chars) in FONTS.items():
        rows, ascent = [], 0
        for cp, w, h, left, top, advance, bits in glyphs(ttf, size, weight, chars):
            rows.append(f"    {{{cp}, {add(bits) if bits else 0}, {w}, {h}, {left}, {top}, {advance}}},")
            if chr(cp) in DIGITS:
                ascent = max(ascent, -top)
        font_src.append(
            f"const sticky::Glyph k{name}_glyphs[] = {{\n" + "\n".join(rows) + "\n};\n"
            f"const sticky::Font {name} = {{{len(rows)}, k{name}_glyphs, kBlob, {ascent}}};\n"
        )

    def ptr(offset: int | None) -> str:
        return "nullptr" if offset is None else f"kBlob + {offset}"

    image_rows = "\n".join(f'    {{"{n}", {{{w}, {h}, {ptr(p)}, {ptr(m)}}}}},' for n, w, h, p, m in images)
    char_rows = "\n".join(f'    "{c}",' for c in characters)
    src = f"""// Generated by firmware/gen/assets.py from assets/ and Nunito; do not edit.
#include "assets.h"

extern const uint8_t kBlob[] asm("_binary_assets_bin_start");

namespace assets {{

const NamedImage kImages[] = {{
{image_rows}
}};
const int kImageCount = {len(images)};

const char *const kCharacters[] = {{
{char_rows}
}};
const int kCharacterCount = {len(characters)};

namespace font {{
{chr(10).join(font_src)}
}}  // namespace font

}}  // namespace assets
"""
    out.mkdir(parents=True, exist_ok=True)
    for name, data in (("assets.bin", bytes(blob)), ("assets.cpp", src.encode())):
        path = out / name
        if not path.exists() or path.read_bytes() != data:
            path.write_bytes(data)
    print(f"{len(images)} images, {len(characters)} characters, {len(FONTS)} fonts, {len(blob) // 1024} KiB")


main()
