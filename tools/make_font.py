#!/usr/bin/env python3
"""Bakes the web page's two typefaces (Alegreya Sans, Grenze Gotisch; both SIL OFL) into font.h,
so the app carries its lettering inside itself and opens no font files.
  python3 tools/make_font.py <google-fonts folder> <DejaVuSans.ttf, for the sharp sign>"""
import sys
from PIL import Image, ImageDraw, ImageFont
gf, dj = sys.argv[1], sys.argv[2]
A = gf + '/ofl/alegreyasans/AlegreyaSans-%s.ttf'
G = gf + '/ofl/grenzegotisch/GrenzeGotisch[wght].ttf'
ascii_ = ''.join(chr(c) for c in range(32, 127))
def grenze(px):
    f = ImageFont.truetype(G, px); f.set_variation_by_axes([500]); return f
sets = [  # name, font, size, characters, outline
    ('F_SMALL', ImageFont.truetype(A % 'Medium', 27), 27, ascii_ + '\u266f\u2212', 0),
    ('F_BODY', ImageFont.truetype(A % 'Bold', 33), 33, ascii_ + '\u266f\u2212', 0),
    ('F_BIG', ImageFont.truetype(A % 'Bold', 60), 60, '0123456789. Hz', 0),
    ('F_PANE', ImageFont.truetype(A % 'Bold', 40), 40, '0123456789', 0),
    ('F_PANE_EDGE', ImageFont.truetype(A % 'Bold', 40), 40, '0123456789', 4),
    ('F_TITLE', grenze(58), 58, ' ' + ''.join(chr(c) for c in range(65, 91)) + ''.join(chr(c) for c in range(97, 123)), 0),
]
data, glyphs, fonts = [], [], []
for name, font, px, chars, edge in sets:
    first = len(glyphs)
    for ch in chars:
        f = font
        if ch == '\u266f': f = ImageFont.truetype(dj, int(px * .8))
        code = {'\u266f': 1, '\u2212': 2}.get(ch, ord(ch))
        im = Image.new('L', (px * 3, px * 3), 0)
        ImageDraw.Draw(im).text((px, px * 2), ch, font=f, fill=255, anchor='ls', stroke_width=edge)
        box = im.getbbox() or (px, px * 2, px, px * 2)
        crop = im.crop(box); w, h = crop.size
        raw = crop.tobytes() if w and h else b''
        nib = [(b * 15 + 127) // 255 for b in raw]
        if len(nib) % 2: nib.append(0)
        glyphs.append((code, w, h, box[0] - px, box[1] - px * 2, f.getlength(ch), len(data)))
        data += [nib[i] << 4 | nib[i + 1] for i in range(0, len(nib), 2)]
    fonts.append((name, first, len(chars), px))
with open('font.h', 'w') as o:
    o.write('/* made by tools/make_font.py: Alegreya Sans and Grenze Gotisch (SIL Open Font License, see licenses/),\n'
            ' * and the sharp sign from DejaVu Sans. 4 bits of coverage per pixel. */\n#include <stdint.h>\n')
    o.write('enum { %s, FONT_COUNT };\n' % ', '.join(f[0] for f in fonts))
    o.write('typedef struct { uint8_t code, w, h; int8_t x, y; float adv; int at; } Glyph;\n')
    o.write('static const Glyph GLYPH[] = {\n' + ''.join('{%d,%d,%d,%d,%d,%.2ff,%d},\n' % g for g in glyphs) + '};\n')
    o.write('static const struct { int first, count, px; } FONT[] = { %s };\n' % ', '.join('{%d,%d,%d}' % f[1:] for f in fonts))
    o.write('static const uint8_t FONT_DATA[] = {\n')
    for i in range(0, len(data), 40): o.write(','.join(map(str, data[i:i + 40])) + ',\n')
    o.write('};\n')
print(len(glyphs), 'glyphs,', len(data), 'bytes')
