"""Regenerate WeatherFont.c/WeatherFont.h from Chinese strings in weather.ino.

Fonts:
  WeatherFont24  24x24  city / temperature
  WeatherFont18  18x18  date / labels / values
  ClockGlyph_*   32x72  big bold clock digits (Impact, condensed)

Only characters used by weather.ino (plus printable ASCII) are stored, in
PROGMEM. Re-run this after changing any displayed Chinese text.
"""

import re
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

SKETCH = Path(__file__).resolve().parent.parent
INO = SKETCH / "weather.ino"
FONT_PATH = r"C:\Windows\Fonts\simsun.ttc"
CLOCK_FONT_PATH = r"C:\Windows\Fonts\impact.ttf"
FONT_INDEX = 0
MATRIX_BYTES = 41 * 32 // 8  # CH_CN.matrix size
THRESHOLD = 160

CONFIGS = [
    # name, ascii_width, width, height, chinese
    ("WeatherFont24", 12, 24, 24, True),
    ("WeatherFont18", 10, 18, 18, True),
]

CLOCK_CHARS = "0123456789:-"
CLOCK_SIZE = 88
CLOCK_W = 32
CLOCK_H = 72
CLOCK_BPR = (CLOCK_W + 7) // 8
CLOCK_MAX_INK_W = 30


def collect_chars(text):
    strings = re.findall(r'"((?:[^"\\]|\\.)*)"', text)
    chars = set()
    for s in strings:
        if any(ord(c) > 127 for c in s):
            chars.update(s)
    return chars


def render_glyph(ch, width, height, font_path=FONT_PATH, size=None):
    font = ImageFont.truetype(font_path, size=size or height, index=FONT_INDEX)
    img = Image.new("L", (width, height), 255)
    ImageDraw.Draw(img).text((0, 0), ch, font=font, fill=0)
    return img


def pack_glyph(img, width, height):
    out = bytearray()
    px = img.load()
    for y in range(height):
        for x0 in range(0, width, 8):
            b = 0
            for k in range(8):
                x = x0 + k
                if x < width and px[x, y] < THRESHOLD:
                    b |= 0x80 >> k
            out.append(b)
    assert len(out) <= MATRIX_BYTES, (width, height, len(out))
    out.extend(b"\x00" * (MATRIX_BYTES - len(out)))
    return bytes(out)


def pack_bitmap(img, width, height):
    out = bytearray()
    px = img.load()
    for y in range(height):
        for x0 in range(0, width, 8):
            b = 0
            for k in range(8):
                x = x0 + k
                if x < width and px[x, y] < THRESHOLD:
                    b |= 0x80 >> k
            out.append(b)
    return bytes(out)


def c_bytes(bs):
    return ",".join(f"0x{b:02X}" for b in bs)


def utf8_index(ch):
    b = ch.encode("utf-8")
    if len(b) > 3:
        raise ValueError(f"only BMP characters supported: {ch!r}")
    b += b"\x00" * (3 - len(b))
    return ",".join(f"0x{x:02X}" for x in b)


def build_clock_glyphs():
    font = ImageFont.truetype(CLOCK_FONT_PATH, size=CLOCK_SIZE, index=FONT_INDEX)
    digit_bbox = font.getbbox("0")
    top = digit_bbox[1]
    bottom = digit_bbox[3]
    band_h = bottom - top

    rendered = {}
    max_ink_w = 1
    for ch in CLOCK_CHARS:
        canvas = Image.new("L", (72, 120), 255)
        ImageDraw.Draw(canvas).text((0, 0), ch, font=font, fill=0)
        band = canvas.crop((0, top, 72, bottom))
        ink_bbox = band.point(lambda v: 255 - v).getbbox()
        if ink_bbox is None:
            continue
        ink = band.crop(ink_bbox)
        rendered[ch] = (ink, ink_bbox[1])
        max_ink_w = max(max_ink_w, ink.width)

    scale = CLOCK_MAX_INK_W / max_ink_w
    glyphs = {}
    for ch, (ink, y_off) in rendered.items():
        new_w = max(1, round(ink.width * scale))
        ink = ink.resize((new_w, ink.height), Image.LANCZOS)
        cell = Image.new("L", (CLOCK_W, CLOCK_H), 255)
        cell.paste(ink, (0, y_off))
        name = {
            "0": "0", "1": "1", "2": "2", "3": "3", "4": "4",
            "5": "5", "6": "6", "7": "7", "8": "8", "9": "9",
            ":": "Colon", "-": "Dash",
        }[ch]
        glyphs[name] = (pack_bitmap(cell, CLOCK_W, CLOCK_H), new_w + 1, ch)
    return glyphs


def main():
    ino_text = INO.read_text(encoding="utf-8")
    cn_chars = collect_chars(ino_text)
    bad = [c for c in cn_chars if ord(c) > 127 and len(c.encode("utf-8")) == 2]
    if bad:
        print("2-byte non-ASCII characters are not supported:", bad)
        sys.exit(1)

    ascii_chars = {chr(c) for c in range(32, 127)}

    parts = ['#include "WeatherFont.h"', ""]
    for name, ascii_width, width, height, with_chinese in CONFIGS:
        chars = sorted(cn_chars | ascii_chars, key=ord) if with_chinese else sorted(ascii_chars, key=ord)
        parts.append(f"const CH_CN {name}_Table[] PROGMEM = {{")
        for ch in chars:
            img = render_glyph(ch, width, height)
            parts.append(f"/* U+{ord(ch):04X} */")
            parts.append("{{%s},{%s}}," % (utf8_index(ch), c_bytes(pack_glyph(img, width, height))))
        parts.append("};")
        parts.append("")
        parts.append(f"cFONT {name} = {{")
        parts.append(f"  {name}_Table,")
        parts.append(f"  sizeof({name}_Table)/sizeof(CH_CN),")
        parts.append(f"  {ascii_width},")
        parts.append(f"  {width},")
        parts.append(f"  {height},")
        parts.append("};")
        parts.append("")

    clock = build_clock_glyphs()
    order = ["0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "Colon", "Dash"]
    for name in order:
        data, _, _ = clock[name]
        parts.append(f"const uint8_t ClockGlyph_{name}[] PROGMEM = {{{c_bytes(data)}}};")
        parts.append("")

    parts.append("const ClockGlyphInfo ClockGlyphs[] = {")
    for name in order:
        _, advance, ch = clock[name]
        parts.append(f"  {{'{ch}', {advance}, ClockGlyph_{name}}},")
    parts.append("};")
    parts.append("const uint8_t ClockGlyphCount = sizeof(ClockGlyphs)/sizeof(ClockGlyphs[0]);")
    parts.append("")

    (SKETCH / "WeatherFont.c").write_text("\n".join(parts), encoding="utf-8", newline="\n")

    header = [
        "#ifndef __WEATHERFONT_H",
        "#define __WEATHERFONT_H",
        "",
        '#include "fonts.h"',
        "#include <pgmspace.h>",
        "",
        "#define CLOCK_GLYPH_W 32",
        "#define CLOCK_GLYPH_H 72",
        "#define CLOCK_GLYPH_BPR 4",
        "",
        "typedef struct {",
        "  char ch;",
        "  uint8_t advance;",
        "  const uint8_t *data;",
        "} ClockGlyphInfo;",
        "",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
        "",
        "extern cFONT WeatherFont24;",
        "extern cFONT WeatherFont18;",
        "extern const ClockGlyphInfo ClockGlyphs[];",
        "extern const uint8_t ClockGlyphCount;",
        "",
        "#ifdef __cplusplus",
        "}",
        "#endif",
        "",
        "#endif",
        "",
    ]
    (SKETCH / "WeatherFont.h").write_text("\n".join(header), encoding="utf-8", newline="\n")
    print(f"Chinese chars: {len(cn_chars)}, total 24/18: {len(cn_chars | ascii_chars)}")
    for name in order:
        print(f"  clock {name}: advance {clock[name][1]}")


if __name__ == "__main__":
    main()
