#!/usr/bin/env python3
"""Render a TrueType font into Adafruit_GFX bitmap font headers (Windows-1250, 0x20-0xFF).

Usage: gen_fonts.py <font.ttf> <Bold|Semibold|...> <out_dir> <digit_height_px>...
Needs Pillow. Writes <out_dir>/Ui<Style><N>px.h defining the GFXfont Ui_<Style><N>px,
where N is the pixel height of the digit "0" (sizes are matched by digit height).
The source font must be the OFL Selawik (or another font whose licence permits this;
keep the neutral Ui_ name if the licence reserves the font name).
"""
import sys
from PIL import Image, ImageDraw, ImageFont


def digit_h(f):
    b = f.getbbox("0", anchor="ls")
    return b[3] - b[1]


def gen(ttf, style, out_dir, dh):
    size = next(s for s in range(8, 80) if digit_h(ImageFont.truetype(ttf, s)) >= dh)
    f = ImageFont.truetype(ttf, size)
    asc, desc = f.getmetrics()
    bm = bytearray()
    gl = []
    for c in range(0x20, 0x100):
        try:
            ch = bytes([c]).decode("cp1250") if c != 0x7F else " "
        except UnicodeDecodeError:  # 0x7F, 0x81, 0x83, 0x88, 0x90, 0x98 are undefined
            ch = " "
        adv = int(round(f.getlength(ch))) if ch != " " or c == 0x20 else 0
        img = Image.new("L", (120, 120), 255)
        d = ImageDraw.Draw(img)
        d.fontmode = "1"
        ox, oy = 30, 80
        d.text((ox, oy), ch, font=f, fill=0, anchor="ls")
        bb = Image.eval(img, lambda v: 255 - v).getbbox()
        if not bb:
            gl.append((len(bm), 0, 0, adv, 0, 0))
            continue
        x0, y0, x1, y1 = bb
        off = len(bm)
        bits = [1 if img.getpixel((x, y)) < 128 else 0 for y in range(y0, y1) for x in range(x0, x1)]
        while len(bits) % 8:
            bits.append(0)
        for i in range(0, len(bits), 8):
            v = 0
            for b in bits[i:i + 8]:
                v = (v << 1) | b
            bm.append(v)
        gl.append((off, x1 - x0, y1 - y0, adv, x0 - ox, y0 - oy))
    name = f"Ui_{style}{dh}px"
    o = [f"const uint8_t {name}Bitmaps[] PROGMEM = {{"]
    for i in range(0, len(bm), 12):
        o.append("  " + ", ".join(f"0x{b:02X}" for b in bm[i:i + 12]) + ("," if i + 12 < len(bm) else ""))
    o.append("};\n")
    o.append(f"const GFXglyph {name}Glyphs[] PROGMEM = {{")
    for i, g in enumerate(gl):
        o.append("  { %5d, %3d, %3d, %3d, %4d, %4d }%s // 0x%02X" % (*g, "," if i < len(gl) - 1 else " };", 0x20 + i))
    o.append(f"\nconst GFXfont {name} PROGMEM = {{\n  (uint8_t  *){name}Bitmaps,\n  (GFXglyph *){name}Glyphs,\n  0x20, 0xFF, {asc + desc} }};\n")
    path = f"{out_dir}/Ui{style}{dh}px.h"
    open(path, "w").write("\n".join(o))
    print(path, "ttf size", size, "bytes", len(bm))


if __name__ == "__main__":
    ttf, style, out_dir = sys.argv[1:4]
    for h in map(int, sys.argv[4:]):
        gen(ttf, style, out_dir, h)
