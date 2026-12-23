#!/usr/bin/env python3
# Draws the PlayStation and Nintendo button pictures in the style of Fallout 3's own prompts (white line art, 64x64, with and
# without a glow): make_button_icons.py <buttons.bin> [preview.png]
# File: "F3RBTN1\0", then for each style (PlayStation, Nintendo), each button (A B X Y LB RB LT RT L3 R3 Back Start, by the
# place on an Xbox pad), plain and glowing: 64 x 64 bytes of opacity.
import sys, math
from PIL import Image, ImageDraw, ImageFont, ImageFilter, ImageChops
S = 8; N = 64 * S
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf'
def new(): im = Image.new('L', (N, N), 0); return im, ImageDraw.Draw(im)
def text(d, cx, cy, s, px, fill=255):
    f = ImageFont.truetype(FONT, int(px * S)); l, t, r, b = d.textbbox((0, 0), s, font=f)
    d.text((cx * S - (l + r) / 2, cy * S - (t + b) / 2), s, font=f, fill=fill)
def crescent(d):                                  # the arc at the right of the game's face buttons
    d.ellipse((13 * S, 14 * S, 49 * S, 50 * S), fill=255)
    d.ellipse((8.5 * S, 15.5 * S, 44.5 * S, 48.5 * S), fill=0)
    d.rectangle((0, 0, 28 * S, N), fill=0)
def face(sym):
    im, d = new(); crescent(d); cx, cy, w = 27, 32, 3.4
    L = lambda *p: d.line([(x * S, y * S) for x, y in p], fill=255, width=int(w * S), joint='curve')
    if sym == 'cross':
        a = 7
        L((cx - a, cy - a), (cx + a, cy + a)); L((cx - a, cy + a), (cx + a, cy - a))
    elif sym == 'circle': r = 8.6; d.ellipse(((cx - r) * S, (cy - r) * S, (cx + r) * S, (cy + r) * S), outline=255, width=int(w * S))
    elif sym == 'square': a = 7.8; d.rectangle(((cx - a) * S, (cy - a) * S, (cx + a) * S, (cy + a) * S), outline=255, width=int(w * S))
    elif sym == 'triangle':
        a = 10; yc = cy + 2; p = [(cx, yc - a), (cx + a * .9, yc + a * .55), (cx - a * .9, yc + a * .55)]
        L(p[0], p[1], p[2], p[0], p[1])
    else: text(d, cx, cy, sym, 23)
    return im
def outline(shape, w=2.6):                        # a closed shape as a line of its own width
    im, d = new(); shape(d, 0, 255); shape(d, w, 0); return im, d
def bumper(label, left):
    def sh(d, i, f):
        x0, y0, x1, y1, r = 12 + i, 19 + i, 52 - i, 45 - i, 3
        d.rounded_rectangle((x0 * S, y0 * S, x1 * S, y1 * S), radius=max(1, (r - i * .5) * S), fill=f)
        b = 13 - i * .4
        if left:
            d.rectangle((x0 * S, y0 * S, (x0 + b) * S, (y0 + b) * S), fill=0 if f else 255); d.pieslice((x0 * S, y0 * S, (x0 + 2 * b) * S, (y0 + 2 * b) * S), 180, 270, fill=f)
        else:
            d.rectangle(((x1 - b) * S, y0 * S, x1 * S, (y0 + b) * S), fill=0 if f else 255); d.pieslice(((x1 - 2 * b) * S, y0 * S, x1 * S, (y0 + 2 * b) * S), 270, 360, fill=f)
    im, d = new(); a, da = new(); sh(da, 0, 255); b, db = new(); sh(db, 2.6, 255)
    # the inner shape is cut out of the outer one
    cut = Image.new('L', (N, N), 0); dc = ImageDraw.Draw(cut)
    x0, y0, x1, y1 = 14.6, 21.6, 49.4, 42.4; q = 11
    dc.rounded_rectangle((x0 * S, y0 * S, x1 * S, y1 * S), radius=1.5 * S, fill=255)
    if left: dc.rectangle((x0 * S, y0 * S, (x0 + q) * S, (y0 + q) * S), fill=0); dc.pieslice((x0 * S, y0 * S, (x0 + 2 * q) * S, (y0 + 2 * q) * S), 180, 270, fill=255)
    else: dc.rectangle(((x1 - q) * S, y0 * S, x1 * S, (y0 + q) * S), fill=0); dc.pieslice(((x1 - 2 * q) * S, y0 * S, x1 * S, (y0 + 2 * q) * S), 270, 360, fill=255)
    im = ImageChops.subtract(a, cut); d = ImageDraw.Draw(im)
    text(d, 32 + (1.5 if left else -1.5), 32.6, label, 17); return im
def trigger(label, left):
    def pts(i):                                   # flared to the outside, round at the inner lower corner
        p = [(17 + i * 1.2, 13 + i), (47 - i, 13 + i), (47 - i, 38)]
        for k in range(0, 11): a = k / 10 * math.pi / 2; p.append((35 - i * 0.2 + (12 - i * .8) * math.cos(a), 38 + (13 - i) * math.sin(a)))
        p += [(15 + i * 1.3, 51 - i)]
        for k in range(1, 10): t = k / 10; p.append((15 + i * 1.3 + (6 * math.sin(math.pi * t)) + 2 * t, 51 - i + t * (13 + i - 51 + i)))
        return [((x if left else 64 - x) * S, y * S) for x, y in p]
    im, d = new(); d.polygon(pts(0), fill=255); d.polygon(pts(2.6), fill=0)
    text(d, 32 + (2.6 if left else -2.6), 31, label, 13.5); return im
def stick(label):
    im, d = new(); text(d, 32, 18, label, 19)
    d.rounded_rectangle((19 * S, 32 * S, 45 * S, 40 * S), radius=4 * S, fill=255); d.rounded_rectangle((28 * S, 36 * S, 36 * S, 49 * S), radius=1 * S, fill=255); return im
def small(sym):
    im, d = new(); d.ellipse((15 * S, 18 * S, 49 * S, 46 * S), outline=255, width=int(2.6 * S))
    L = lambda x0, y0, x1, y1, w=2.8: d.line((x0 * S, y0 * S, x1 * S, y1 * S), fill=255, width=int(w * S))
    if sym == 'options': [L(26, y, 38, y, 2.2) for y in (27.5, 32, 36.5)]
    if sym == 'touch': d.rounded_rectangle((25 * S, 27 * S, 39 * S, 37 * S), radius=2 * S, outline=255, width=int(2.2 * S))
    if sym in ('plus', 'minus'): L(26, 32, 38, 32)
    if sym == 'plus': L(32, 26, 32, 38)
    return im
SETS = [[face('cross'), face('circle'), face('square'), face('triangle'), bumper('L1', 1), bumper('R1', 0), trigger('L2', 1), trigger('R2', 0), stick('L3'), stick('R3'), small('touch'), small('options')],
        [face('B'), face('A'), face('Y'), face('X'), bumper('L', 1), bumper('R', 0), trigger('ZL', 1), trigger('ZR', 0), stick('L'), stick('R'), small('minus'), small('plus')]]
out = b'F3RBTN1\0'; sheet = Image.new('L', (12 * 64, 4 * 64), 0)
for s, st in enumerate(SETS):
    for i, im in enumerate(st):
        plain = im.resize((64, 64), Image.LANCZOS)
        halo = plain.filter(ImageFilter.GaussianBlur(2.2)).point(lambda v: min(255, int(v * 0.55)))
        glow = ImageChops.lighter(plain, halo)
        out += plain.tobytes() + glow.tobytes()
        sheet.paste(plain, (i * 64, s * 128)); sheet.paste(glow, (i * 64, s * 128 + 64))
open(sys.argv[1], 'wb').write(out)
if len(sys.argv) > 2: sheet.resize((sheet.width * 2, sheet.height * 2)).save(sys.argv[2])
