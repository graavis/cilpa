"""Builds the condensed title-card face from Noto Serif JP Black (SIL OFL 1.1).
usage: make_font.py <fontsource noto-serif-jp files dir> <out.woff2>"""
import sys, glob, re, io
from fontTools.ttLib import TTFont, newTable
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.fontBuilder import FontBuilder
src, out = sys.argv[1:3]
SX, KX = 0.60, 0.74            # width of the Latin and of the kana
latin = "".join(map(chr, range(0x20, 0x7F))) + "\u00d7\u00b7\u2013\u2019ĀāĒēĪīŪūŠšŽžČčĢģĶķĻļŅņ"
kanji = "ダーヴィスはちょうかっこいい"
want = {c: None for c in latin + kanji}
files = sorted(glob.glob(src + "/noto-serif-jp-*-900-normal.woff2"), key=lambda f: "latin-900" not in f)
for f in files:
    if all(want.values()): break
    font = TTFont(f); cmap = font.getBestCmap()
    for c in want:
        if want[c] is None and ord(c) in cmap: want[c] = (font, cmap[ord(c)])
missing = [c for c, v in want.items() if v is None]; print("missing", missing)
upm = next(v for v in want.values() if v)[0]["head"].unitsPerEm
glyphs, metrics, cm = {".notdef": TTGlyphPen(None).glyph()}, {".notdef": (300, 0)}, {}
for c, v in want.items():
    if not v: continue
    font, g = v; gs = font.getGlyphSet(); sx = KX if c in kanji else SX
    pen = TTGlyphPen(None); gs[g].draw(TransformPen(Cu2QuPen(pen, 1.0, reverse_direction="CFF " in font), (sx, 0, 0, 1, 0, 0)))
    n = "u%04X" % ord(c); glyphs[n] = pen.glyph(); cm[ord(c)] = n; metrics[n] = (round(gs[g].width * sx), 0)
fb = FontBuilder(upm, isTTF=True); fb.setupGlyphOrder(list(glyphs)); fb.setupCharacterMap(cm); fb.setupGlyf(glyphs)
gl = fb.font["glyf"]; fb.setupHorizontalMetrics({n: (w, getattr(gl[n], "xMin", 0) or 0) for n, (w, _) in metrics.items()})
fb.setupHorizontalHeader(ascent=round(.88 * upm), descent=-round(.12 * upm))
fb.setupNameTable({"familyName": "Cilpa Mincho", "styleName": "Black", "licenseDescription": "Derived from Noto Serif JP, SIL Open Font License 1.1", "copyright": "Copyright 2012 Google Inc. All Rights Reserved."})
fb.setupOS2(sTypoAscender=round(.88 * upm), sTypoDescender=-round(.12 * upm), usWinAscent=upm, usWinDescent=round(.25 * upm)); fb.setupPost()
fb.font.flavor = "woff2"; fb.save(out)
