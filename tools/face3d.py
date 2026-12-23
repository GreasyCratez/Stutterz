"""Stutterz's PEDAL / HIDDEN page as a stomp3d scene (0.2.0): the artwork, the hardware, in the flat page's own positions.
The bone-enamel sampler with its wireframe landscape and the taupe hidden-options panel lie side by side on the desk.
make_skin.py --scene exports it, tools/stomp3d/bake.py bakes it into tools/chassis/. MIT, (c) 2026 GreasyCratez.
"""
import math
import os
import random
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
import stomp3d  # noqa: E402
import gc_mark  # noqa: E402
import skin  # noqa: E402

SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
HEAVY = os.path.join(HERE, "fonts", "Barlow-BlackItalic.ttf")
K = stomp3d.K

FACE = (10, 6, 612, 616)
HID = (658, 6, 612, 616)
STRIP = 204
K1Y, K2Y = 64, 218
KNOB, HKNOB, LEVEL_KNOB = 76, 76, 66
NAME_DY, ALIAS_DY, WIN_DY = 46, 65, 89   # printed name / what hides under it / value window, below a knob's centre
HWIN_DY = 79                             # the hidden panel has no second line
WIN_W, WIN_H = 110, 26
CAP_Y, TOG_Y, TOG_S = 339, 373, .9
ICON_Y, LEG_Y = 405, 429                 # the drawn symbols, the choice words
WORD_Y = 483
LED_Y, FS_Y, FS = 522, 575, 72
PRE_Y = 566
LV_Y = 486                               # LEVEL
KEY_Y = 560

BONE, BONE_LO = (212, 205, 189), (199, 191, 174)
PRINT = (56, 50, 48)
SOFT = (78, 70, 66)
CREAM = (252, 249, 242)
HILL, HILL_LIT = (56, 50, 48), (112, 103, 98)
MESH = (206, 199, 189)
HID_C, HID_LO = (96, 89, 86), (70, 64, 62)
HTEXT = (252, 248, 240)
HLINE = (226, 218, 205)

TYPE_FONT = (16.5, -.35)                 # size, letter spacing: the three long words just fit the strip
TYPE = ("TIMING", "CONDITION", "PLAYBACK")
FADE = ("SLOW", "USER", "FAST")
ANIMATE = ("VIBRATO", "NONE", "CHORUS")
ROUTES = ("GLITCH", "BOTH", "FREEZE")


def cx(panel, col):
    return panel[0] + STRIP // 2 + STRIP * col


def row(words, size=17.0, track=.4, pad=6, gap=1, shift=0, k=.94):
    """Printed choices side by side, each pill as wide as its word: [(flat offset of its centre, pill width)].
    k = how large the page shows this part of the box."""
    ws = [int(round(stomp3d.text_width(SEMI, size, t, track) + 2 * pad)) for t in words]
    x, out = shift - (sum(ws) + gap * (len(ws) - 1)) / 2, []
    for w in ws:
        out.append((int(round((x + w / 2) / k)), w))
        x += w + gap
    return out


def rows(col):
    """The three choices under a face toggle. TYPE's words are the longest: they run on a little to the right."""
    if col == 0:
        return row(TYPE, *TYPE_FONT, 4, 0, shift=13.5, k=.968)
    return row(FADE, 17.0, .4, 5, 2, shift=3, k=.968) if col == 1 else row(ANIMATE, 16.5, 0, 5, 0, shift=1, k=.968)


def canvas(v=0):
    return Image.new("L", (stomp3d.W * K, stomp3d.HT * K), v)


def scaled(box):
    return [v * K for v in box]


# --- the wireframe landscape ----------------------------------------------------------------------------------------
def hills(u, v):
    """Height of the land, -1..1; u across (-1.. 1 on the face), v = 0 far .. 1 near."""
    h = .62 * math.exp(-((u + .66) / .24) ** 2) + .72 * math.exp(-((u - .80) / .22) ** 2) + .42 * math.exp(-((u - .20) / .26) ** 2) \
        - .42 * math.exp(-((u + .27) / .20) ** 2)
    far = h + .10 * math.sin(u * 23) * math.exp(-v * 6)
    roll = .55 * math.sin(u * 3.4 + v * 5.2 + .6) + .35 * math.sin(u * 6.1 - v * 6.4 + 2.0) + .3 * math.sin(v * 11 + u * 1.4)
    k = min(1, v * 2.6)
    return far * (1 - k) + roll * k


def land(u, v):
    d = v ** 1.55
    x = FACE[0] + FACE[2] / 2 + u * (FACE[2] / 2) * (1.0 + 1.55 * d)
    y = 460 + (690 - 460) * d - hills(u, v) * (15 + 10 * d)
    return x, max(447.5, y)


def landscape(pr, clip, quiet):
    """Painted from the horizon forward, so a near hill hides what lies behind it. quiet = "L" canvas: where the mesh dims."""
    nr, nc, sub = 34, 58, 3
    us = [-1.5 + 3.0 * i / (nc * sub) for i in range(nc * sub + 1)]
    grid = [[land(u, (j / nr) ** 1.12) for u in us] for j in range(nr + 1)]
    ground = Image.new("RGBA", pr.im.size, (0, 0, 0, 0))
    mesh = Image.new("RGBA", pr.im.size, (0, 0, 0, 0))
    g, m = stomp3d.ScaledDraw(ground), stomp3d.ScaledDraw(mesh)
    m_raw = ImageDraw.Draw(mesh)
    for j in range(nr):
        a, b = grid[j], grid[j + 1]
        t = j / nr
        for i in range(nc * sub):
            q = [a[i], a[i + 1], b[i + 1], b[i]]
            if max(p[0] for p in q) < 0 or min(p[0] for p in q) > 640:
                continue
            u = us[i]
            v0, v1 = (j / nr) ** 1.12, ((j + 1) / nr) ** 1.12
            lit = .40 + (hills(u - .05, v0) - hills(u + .05, v0)) * 1.0 + (hills(u, v1) - hills(u, v0)) * .55     # sun from the left
            lit = max(0, min(1, lit)) * (.9 - .30 * t)
            c = tuple(int(HILL[k] + (HILL_LIT[k] - HILL[k]) * lit) for k in range(3))
            poly = [(q[0][0] - .2, q[0][1]), (q[1][0] + .2, q[1][1]), (q[2][0] + .2, q[2][1] + .4), (q[3][0] - .2, q[3][1] + .4)]
            g.polygon(poly, fill=c + (255,))
            m_raw.polygon([(x * K, y * K) for x, y in poly], fill=(0, 0, 0, 0))                    # hides the lines behind
        w = .55 + .75 * t
        al = int(150 + 70 * t)
        for i in range(0, nc * sub + 1, sub):
            if -10 < a[i][0] < 650:
                m.line([a[i], b[i]], fill=MESH + (al,), width=w, caps=False)
        for line in (a, b):
            pts = [p for p in line if -20 < p[0] < 660]
            if len(pts) > 1:
                m.line(pts, fill=MESH + (al,), width=w, caps=False)
    ground.putalpha(ImageChops.multiply(ground.getchannel("A"), clip))
    pr.im.alpha_composite(ground)
    # the light of the horizon and a deeper foreground
    ridge = [p for p in grid[0] if -5 < p[0] < 645]
    with pr.layer(opacity=.42, blur=9, mask=ImageChops.multiply(clip, ground.getchannel("A"))) as d:
        d.line([(x, y + 3) for x, y in ridge], fill=(214, 196, 176, 255), width=15)
    mesh.putalpha(ImageChops.multiply(ImageChops.multiply(mesh.getchannel("A"), clip), quiet))
    pr.im.alpha_composite(mesh)
    with pr.layer(mask=clip) as d:
        d.line(ridge, fill=PRINT + (255,), width=2.4)
        d.line([(x, y + 1.7) for x, y in ridge], fill=(238, 229, 214, 235), width=1.0)
    pr.raise_mask(ground.getchannel("A"), 34)


def wordmark(pr, x, y):
    """STUTTERZ, heavy italic, raised off the hills."""
    track, size = 2.2, 62.0
    while stomp3d.text_width(HEAVY, size, "STUTTERZ", track) > 288:
        size -= .5
    f = ImageFont.truetype(HEAVY, int(size * K))
    ws = [f.getlength(c) / K for c in "STUTTERZ"]
    tw = sum(ws) + track * 7
    cap = f.getbbox("H")
    ch = (cap[3] - cap[1]) / K
    m = canvas()
    d = ImageDraw.Draw(m)
    u, places = x - tw / 2, []
    for c, w in zip("STUTTERZ", ws):
        d.text((u * K, (y - ch / 2) * K - cap[1]), c, font=f, fill=255)
        b = d.textbbox((u * K, 0), c, font=f)
        places.append((c, b[0] / K, b[2] / K))
        u += w + track
    everything = (0, 0, stomp3d.W, stomp3d.HT)
    halo = m.filter(ImageFilter.MaxFilter(4 * K + 1)).filter(ImageFilter.GaussianBlur(7 * K))
    with pr.layer(opacity=.95, mask=halo) as e:
        e.rectangle(everything, fill=(38, 33, 31, 255))
    side = m
    for k in range(1, 9):                                                # the letters' own thickness, down and to the right
        side = ImageChops.lighter(side, ImageChops.offset(m, int(k * 1.6), int(k * 2)))
    with pr.layer(mask=side) as e:
        e.rectangle(everything, fill=(24, 20, 19, 255))
    with pr.layer(mask=m) as e:
        e.rectangle(everything, fill=CREAM + (255,))
        for k in range(20):                                              # a warm breath at the foot of the letters
            t = k / 19
            e.rectangle([0, y + ch * (-.02 + .54 * t), stomp3d.W, y + ch * .6], fill=(int(252 - 14 * t), int(249 - 17 * t), int(242 - 20 * t), 255))
    pr.raise_mask(m, 62)
    for c, a, b in places:                                               # letter by letter: a Q-Link frame may pass between two
        pr.note(c, (a + 1.2, y - ch / 2, b - 1.2, y + ch / 2), size, CREAM)


# --- small printed symbols ------------------------------------------------------------------------------------------
def symbol(d, kind, x, y, c):
    """The pedal's drawn choices, about 24 x 15 px. kind = 'TYPE0' ... 'ANIMATE2'."""
    w = 2.5
    if kind == "TYPE0":                                                  # timing: a grid of steps
        for a in (-1, 0, 1):
            for b in (-1, 0, 1):
                d.ellipse([x + a * 7 - 1.9, y + b * 5.4 - 1.9, x + a * 7 + 1.9, y + b * 5.4 + 1.9], fill=c)
    elif kind == "TYPE1":                                                # condition: broken blocks
        for a, b, e, f in ((-11.5, .5, -4.5, 7.5), (-3.2, -7.5, 4.2, 7.5), (5.5, 3, 11.5, 7.5), (5.5, -5, 9.5, -1)):
            d.rectangle([x + a, y + b, x + e, y + f], fill=c)
    elif kind == "TYPE2":                                                # playback: two lanes, there and back
        for s, dy in ((1, -4), (-1, 4)):
            d.line([(x - s * 11, y + dy), (x + s * 6, y + dy)], fill=c, width=w, caps=False)
            d.polygon([(x + s * 12, y + dy), (x + s * 4.5, y + dy - 4.2), (x + s * 4.5, y + dy + 4.2)], fill=c)
    elif kind == "FADE0":                                                # slow: a long fall
        d.line([(x - 12, y - 6), (x - 7, y - 6), (x + 12, y + 6)], fill=c, width=w)
    elif kind == "FADE1":                                                # user: somebody
        d.ellipse([x - 3.8, y - 8, x + 3.8, y - .4], fill=c)
        d.pieslice([x - 8, y + .8, x + 8, y + 14.4], 180, 360, fill=c)
    elif kind == "FADE2":                                                # fast: up and straight down again
        d.line([(x - 12, y + 6), (x - 5, y - 6), (x + 5, y - 6), (x + 12, y + 6)], fill=c, width=w)
    elif kind == "ANIMATE1":                                             # none
        d.line([(x - 6, y - 6), (x + 6, y + 6)], fill=c, width=w)
        d.line([(x - 6, y + 6), (x + 6, y - 6)], fill=c, width=w)
    else:                                                                # vibrato: one wave; chorus: a close, deep one
        n = 1.5 if kind == "ANIMATE0" else 3.5
        h = 5.0 if kind == "ANIMATE0" else 6.2
        d.line([(x - 12 + 24 * i / 60, y - h * math.sin(math.tau * n * i / 60)) for i in range(61)], fill=c, width=w if n < 2 else 2.2)


def bracket(d, x, sgn, top, foot):
    """The thin routing line that ties a knob to its toggle."""
    r = 13
    pts = [(x, top), (x, foot - r)] + [(x - sgn * (r - r * math.cos(math.radians(t))), foot - r + r * math.sin(math.radians(t))) for t in range(0, 91, 6)]
    d.line(pts + [(x - sgn * (r + 6), foot)], fill=SOFT, width=1.4)


def face(pr):
    clip = canvas()
    ImageDraw.Draw(clip).rounded_rectangle(scaled((FACE[0] + 8, FACE[1] + 8, FACE[0] + FACE[2] - 8, FACE[1] + FACE[3] - 8)), radius=24 * K, fill=255)
    mid, left, right = cx(FACE, 1), cx(FACE, 0), cx(FACE, 2)
    quiet = canvas(255)                                                  # the mesh dims under small words
    qd = ImageDraw.Draw(quiet)
    for b in ((left + 38, 564, left + 104, 588), (right - 104, 564, right - 38, 588), (mid - 78, 552, mid - 38, 580), (mid + 38, 552, mid + 78, 580),
              (mid - 38, 508, mid + 38, 540), (mid - 158, 455, mid + 158, 512)):
        qd.rounded_rectangle(scaled(b), radius=10 * K, fill=36)
    qd.rounded_rectangle(scaled((mid - 40, 574, mid + 106, 632)), radius=10 * K, fill=8)
    landscape(pr, clip, quiet.filter(ImageFilter.GaussianBlur(6 * K)))
    wordmark(pr, mid - 4, WORD_Y)            # a hair to the left: two Q-Link frames pass between its letters
    d = pr.d
    names = ((("SIZE", "SENSITIVITY"), ("ERROR", "ERROR BLEND")), (("MIX", "BALANCE"), ("SUSTAIN", "USER")), (("OCTAVE", "DUCK DEPTH"), ("TEXTURE", "EQ")))
    for col, both in enumerate(names):
        x = cx(FACE, col)
        for (name, alias), ky in zip(both, (K1Y, K2Y)):
            pr.text((x, ky + NAME_DY), name, SEMI, 22, PRINT, track=1.8)
            pr.text((x, ky + ALIAS_DY), alias, SEMI, 17.5, SOFT, track=.8)          # what hides under it
        pr.text((x, CAP_Y), ("TYPE", "FADE", "ANIMATE")[col], SEMI, 19, PRINT, track=2.4)
        for s in (-1, 1):                                                # the little arrows either side of the lever
            ax = x + s * 53
            d.polygon([(ax + s * 5.5, TOG_Y), (ax - s * 4, TOG_Y - 6), (ax - s * 4, TOG_Y + 6)], fill=SOFT)
            pr.note("arrow", (ax - 5.5, TOG_Y - 6, ax + 5.5, TOG_Y + 6), None, SOFT)
        for k, (dx, _) in enumerate(rows(col)):
            symbol(d, ("TYPE", "FADE", "ANIMATE")[col] + str(k), x + dx, ICON_Y, PRINT)
            pr.note("symbol %s %d" % (("TYPE", "FADE", "ANIMATE")[col], k + 1), (x + dx - 12, ICON_Y - 7.5, x + dx + 12, ICON_Y + 7.5), None, PRINT)
    bracket(d, left + 86, 1, K2Y - 34, TOG_Y + 13)
    bracket(d, right - 86, -1, K1Y + 45, TOG_Y + 13)
    pr.text((left + 67, 576), "GLITCH", SEMI, 17, CREAM, track=0)
    pr.text((right - 70, 576), "FREEZE", SEMI, 17, CREAM, track=0)
    pr.text((mid, 604), "PRESET", SEMI, 18, CREAM, track=2)
    pr.mark(gc_mark, mid + 70, 592, 56, CREAM)


def hidden(pr):
    d = pr.d
    d.rounded_rectangle([HID[0] + 9, HID[1] + 9, HID[0] + HID[2] - 9, HID[1] + HID[3] - 9], radius=17, outline=HLINE, width=1.2)
    for c in (1, 2):
        for y in range(28, 600, 9):
            d.ellipse([HID[0] + STRIP * c - 1.1, y, HID[0] + STRIP * c + 1.1, y + 2.2], fill=(166, 157, 150))
    pr.text((HID[0] + 26, 520), "HIDDEN OPTIONS", SEMI, 17.5, HLINE, track=3.4, angle=90)
    names = (("SENSITIVITY", "ERROR BLEND"), ("BALANCE", "USER FADE"), ("DUCK DEPTH", "EQ"))
    under = (("SIZE", "ERROR"), ("MIX", "SUSTAIN"), ("OCTAVE", "TEXTURE"))
    ends = ((("LESS", "MORE"), ("ONE", "ALL 3")), (("FREEZE", "GLITCH"), ("SHORT", "LONG")), (("LESS", "MORE"), ("DARK", "THIN")))
    for col in range(3):
        x = cx(HID, col)
        for ky, n, u, (a, b) in zip((K1Y, K2Y), names[col], under[col], ends[col]):
            pr.text((x, ky + NAME_DY + 5), n, SEMI, 20, HTEXT, track=1.4)
            pr.text((x - (86 if col == 0 else 91), ky - (38 if ky == K1Y else 43)), u, SEMI, 17.5, HLINE, track=.1, anchor="lm")   # the control it hides under
            pr.text((x - 66, ky + 30), a, SEMI, 17.5, HLINE, track=.4)
            pr.text((x + 66, ky + 30), b, SEMI, 17.5, HLINE, track=.4)
        pr.text((x, CAP_Y), ("ERROR ROUTE", "SUSTAIN ROUTE", "FX ROUTE")[col], SEMI, 19, HTEXT, track=1.6)
    c0, c1, c2 = (cx(HID, c) for c in range(3))
    pr.text((c0, KEY_Y - 62), "DRY KILL", SEMI, 19, HTEXT, track=1.6)
    pr.text((c2, KEY_Y - 62), "TRAILS", SEMI, 19, HTEXT, track=1.6)
    pr.text((c1, LV_Y + 43.5), "LEVEL", SEMI, 20, HTEXT, track=1.4)
    pr.text((c1, LV_Y + 62.5), "OURS: WET TRIM", SEMI, 17.5, HLINE, track=.8)


def build(widgets):
    """widgets = make_skin.face_widgets(): every live control in flat positions."""
    sc = stomp3d.Scene(
        slabs=[dict(id="face", rect=list(FACE), height=.95, radius=30, color=BONE, color2=BONE_LO, finish="gloss",
                    jacks=[[-1, 330], [-1, 440], [1, 330], [1, 440]], dips=[[203, 315], [317, 429]]),
               dict(id="hidden", rect=list(HID), height=.42, radius=24, color=HID_C, color2=HID_LO, finish="satin", bevel=.07)],
        styles={"taupe": dict(shape="dome", height=.30, skirt=(110, 99, 94), cap_color=(98, 88, 84), cap=.76)})
    pr = sc.print
    face(pr)
    hidden(pr)
    on_face = lambda w: w["cx"] < 640  # noqa: E731
    skin.scene(sc, widgets, SEMI, window=lambda w: (58, 51, 48) if on_face(w) else (30, 26, 25),
               rim=lambda w: (150, 140, 131) if on_face(w) else (138, 128, 121), key=(52, 46, 44))
    return sc
