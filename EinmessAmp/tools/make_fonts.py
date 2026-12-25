#!/usr/bin/env python3
"""Erzeugt src/fonts.h (geglättete VLW-Schriften mit Umlauten) aus DejaVu Sans.
Nur nötig, wenn Schriftgrößen oder Zeichen geändert werden:  python3 tools/make_fonts.py"""
import struct
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

DIR = "/usr/share/fonts/truetype/dejavu/"
TEXT = "".join(map(chr, range(0x21, 0x7F))) + "ÄÖÜäöüß°±–…→"
FONTS = [("font_small", "DejaVuSans.ttf", 14, TEXT),
         ("font_medium", "DejaVuSans-Bold.ttf", 18, TEXT),
         ("font_big", "DejaVuSans-Bold.ttf", 52, "0123456789-–")]


def vlw(path, size, chars):
    font = ImageFont.truetype(path, size)
    ascent, descent = font.getmetrics()
    head, bitmaps = b"", b""
    chars = sorted(set(chars))
    for ch in chars:
        x0, y0, x1, y1 = font.getbbox(ch, anchor="ls")
        w, h = x1 - x0, y1 - y0
        img = Image.new("L", (w, h), 0)
        ImageDraw.Draw(img).text((-x0, -y0), ch, font=font, fill=255, anchor="ls")
        head += struct.pack(">7i", ord(ch), h, w, round(font.getlength(ch)), -y0, x0, 0)
        bitmaps += img.tobytes()
    return struct.pack(">6i", len(chars), 11, size, 0, ascent, descent) + head + bitmaps


out = ["// Automatisch erzeugt von tools/make_fonts.py aus DejaVu Sans (freie Lizenz).",
       "#pragma once", "#include <cstdint>"]
for name, file, size, chars in FONTS:
    data = vlw(DIR + file, size, chars)
    out.append(f"static const uint8_t {name}[{len(data)}] = {{")
    out += [",".join(map(str, data[i:i + 32])) + "," for i in range(0, len(data), 32)]
    out.append("};")
Path(__file__).parent.parent.joinpath("src/fonts.h").write_text("\n".join(out) + "\n", encoding="utf-8")
