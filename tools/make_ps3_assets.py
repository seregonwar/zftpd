#!/usr/bin/env python3
"""Generate assets/ps3 (screen font, logo, QR codes and XMB icon).

Needs Pillow and qrcode. Run it again when a link below changes.

usage: make_ps3_assets.py <OpenSans-Semibold.ttf>

font.bin: big-endian u16 left edge of each glyph plus the end of the last one,
then 64 rows of 8-bit coverage. Glyphs are ASCII 32-126, the symbols drawn below
and the accented letters U+00C0-U+00FF. logo.bin: 128x128 RGBA. qr.bin: 29x29 bytes for each link, 1 is dark.
"""

from pathlib import Path
import struct
import sys

from PIL import Image, ImageDraw, ImageFont
import qrcode

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "assets" / "ps3"
CELL = 64
EM = 46
# Same order as the captions in src/platform/ps3/ps3_ui.c.
LINKS = (
    "https://www.seregonwar.com/donations",
    "https://github.com/seregonwar/zftpd",
    "https://x.com/SeregonWar",
)


def symbols():
    """Triangle, circle, cross, square, arrow down, arrow up (codes 127-132)."""
    s = 8  # supersampling
    for kind in range(6):
        image = Image.new("L", (56 * s, CELL * s))
        draw = ImageDraw.Draw(image)
        line = lambda *p, w=5: draw.line([(x * s, y * s) for x, y in p], 255, w * s, "curve")
        if kind < 4:
            draw.ellipse([4 * s, 10 * s, 52 * s, 58 * s], None, 255, 3 * s)
        if kind == 0:
            line((28, 21), (39, 41), (17, 41), (28, 21), (39, 41), w=4)
        elif kind == 1:
            draw.ellipse([17 * s, 23 * s, 39 * s, 45 * s], None, 255, 4 * s)
        elif kind == 2:
            line((19, 25), (37, 43), w=4)
            line((37, 25), (19, 43), w=4)
        elif kind == 3:
            draw.rectangle([18 * s, 24 * s, 38 * s, 44 * s], None, 255, 4 * s)
        else:
            tip, tail = (50, 18) if kind == 4 else (18, 50)
            step = -14 if kind == 4 else 14
            line((28, tail), (28, tip))
            line((14, tip + step), (28, tip), (42, tip + step))
        yield image.resize((56, CELL), Image.LANCZOS)


def main():
    font = ImageFont.truetype(sys.argv[1], EM)

    def letter(code):
        width = round(font.getlength(chr(code))) + 2
        image = Image.new("L", (width, CELL))
        ImageDraw.Draw(image).text((1, 0), chr(code), 255, font)
        return image

    glyphs = [letter(code) for code in range(32, 127)]
    glyphs += symbols()
    glyphs += [letter(code) for code in range(0xC0, 0x100)]

    edges = [0]
    for glyph in glyphs:
        edges.append(edges[-1] + glyph.width)
    atlas = Image.new("L", (edges[-1], CELL))
    for x, glyph in zip(edges, glyphs):
        atlas.paste(glyph, (x, 0))
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "font.bin").write_bytes(struct.pack(f">{len(edges)}H", *edges) + atlas.tobytes())

    logo = Image.open(ROOT / "assets" / "zftpd-logo.png").convert("RGBA")
    mark = logo.crop((1037, 230, 1779, 972))
    (OUT / "logo.bin").write_bytes(mark.resize((128, 128), Image.LANCZOS).tobytes())

    codes = bytearray()
    for link in LINKS:
        code = qrcode.QRCode(3, qrcode.constants.ERROR_CORRECT_M, border=0)
        code.add_data(link)
        code.make(fit=False)
        codes += bytes(int(dark) for row in code.get_matrix() for dark in row)
    (OUT / "qr.bin").write_bytes(codes)

    icon = Image.new("RGBA", (320, 176))
    for y in range(176):
        t = y / 175
        shade = tuple(round(a + (b - a) * t) for a, b in ((11, 11), (95, 45), (140, 99)))
        icon.paste(shade + (255,), (0, y, 320, y + 1))
    small = mark.resize((132, 132), Image.LANCZOS)
    word = logo.crop((1040, 1010, 1790, 1255)).resize((152, 50), Image.LANCZOS)
    icon.alpha_composite(small, (12, 22))
    icon.alpha_composite(word, (154, 66))
    icon.convert("RGB").save(OUT / "ICON0.PNG", optimize=True)


if __name__ == "__main__":
    main()
