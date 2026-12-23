#!/usr/bin/env python3
"""Stutterz skin: writes Plugin Skins (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

Built the GenLoss / MoodRing way (same geometry, same widgets, same tabs), laid out like the Onward's enclosure: three
vertical strips (SIZE / ERROR / TYPE / GLITCH, MIX / SUSTAIN / FADE / preset, OCTAVE / TEXTURE / ANIMATE / FREEZE) on a
warm greige body with dark knobs and a cream pointer, contour lines under our own STUTTERZ lettering. No brand, logo or
product name of the real pedal anywhere; our name and GreasyCratez (the woodpecker motif was taken off the pages in 0.1.2; it stays only in the BENT copper).

Five tabs (function keys):
  PEDAL   the pedal face as three vertical strips. Each strip is one Q-Link bank (a column of four). To its right the
          HIDDEN OPTIONS panel, each option under the control it hides beneath (plus ours: LEVEL, LOCK buttons).
  HIDDEN  the same screen; the Q-Links now drive the three hidden columns (one bank each).
  DIPS    the two red dip switch banks (CONTROL, CUSTOMIZE), laid out like the pedal's top edge: touch switches,
          and four Q-Link banks of four adjacent switches.
  MIDI    expression, ramp speed, MIDI channel (one Q-Link row), ramping, sync / tap tempo, resample buttons, preset
          save, CC chart.
  BENT    the circuit-bent sampler board (tools/bent_board.py, shared by the family; tools/bent_spec.py), two Q-Link
          columns: Bit Flip, Addr Skip, Drift, Starve | Leak, Hum, RAM 16/12/8 bit, BEND.

One layout table drives both the TUI.json and the preview renders, so the previews show exactly the geometry the MPC
gets (text is approximate: the MPC draws labels in Titillium Web).

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--marker-font <path, mock-ups only>]
"""
import argparse
import json
import math
import os
import random
import shutil
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, menu_overlay_data, overlay_component)
import bent_board  # noqa: E402  the BENT page (0.2.0), shared look across the GreasyCratez family
import bent_spec   # noqa: E402
import face3d      # noqa: E402  the PEDAL / HIDDEN page as a 3D scene (tools/stomp3d)
import stomp3d     # noqa: E402
import skin        # noqa: E402  (tools/stomp3d/skin.py)

CHASSIS = os.path.join(HERE, "chassis")
CH = None           # stomp3d.Chassis, loaded in main()
VALUE_COL = (255, 251, 243)

FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
FONT_MED = os.path.join(HERE, "fonts", "BarlowSemiCondensed-Medium.ttf")
FONT_HEAVY = os.path.join(HERE, "fonts", "Barlow-BlackItalic.ttf")     # OFL (Barlow, same licence as OFL.txt)

# ------------------------------------------------------------------------------------------------------------------
# Parameters: a mirror of src/gen_params.h (checked against build/params.json)
# ------------------------------------------------------------------------------------------------------------------
PARAMS = ["Level", "Size", "Error", "Type", "Glitch", "Mix", "Sustain", "Fade", "Preset", "Octave", "Texture", "Animate", "Freeze",
          "Glitch Lock", "Freeze Lock", "Sensitivity", "Error Blend", "Error Route", "Dry Kill", "Balance", "User Fade",
          "Sustain Route", "Duck Depth", "EQ", "Fx Route", "Trails",
          "Ramp Size", "Ramp Error", "Ramp Sustain", "Ramp Texture", "Ramp Octave", "Bounce", "Sweep", "Polarity",
          "Miso", "Spread", "Latch", "Sidechain", "Duck", "Reverse", "Half Speed", "Manual",
          "Ramp Speed", "Ramping", "Expression", "Exp Active", "MIDI Ch", "Sync", "Tap", "Retrig G", "Retrig F", "Save Left", "Save Right",
          "Bit Flip", "Addr Skip", "Drift", "Starve", "Leak", "Hum", "RAM", "Bend"]
P = {n: i for i, n in enumerate(PARAMS)}
ROUTE = ["Glitch", "Both", "Freeze"]
CHOICES = {"Type": ["Timing", "Condition", "Playback"], "Fade": ["Slow", "User", "Fast"], "Preset": ["Left", "Live", "Right"],
           "Animate": ["Vibrato", "None", "Chorus"], "Error Route": ROUTE, "Sustain Route": ROUTE, "Fx Route": ROUTE,
           "Sweep": ["Bottom", "Top"], "Polarity": ["Fwd", "Rev"], "Ramping": ["Stop", "Run"], "RAM": ["16 bit", "12 bit", "8 bit"]}
BOOLS = ["Glitch", "Freeze", "Glitch Lock", "Freeze Lock", "Dry Kill", "Trails", "Ramp Size", "Ramp Error", "Ramp Sustain",
         "Ramp Texture", "Ramp Octave", "Bounce", "Miso", "Spread", "Latch", "Sidechain", "Duck", "Reverse", "Half Speed", "Manual",
         "Exp Active", "Sync", "Tap", "Retrig G", "Retrig F", "Save Left", "Save Right", "Bend"]


def H(name):
    return "Parameter %d" % P[name]


# ------------------------------------------------------------------------------------------------------------------
# Palette: the pedal's warm greige and taupe
# ------------------------------------------------------------------------------------------------------------------
BODY_HI = (224, 219, 206)     # warm putty enclosure, light at the top
BODY_LO = (212, 206, 192)     # barely deeper at the bottom
PRINT = (68, 64, 62)          # dark warm-grey print
PRINT_SOFT = (118, 111, 107)
CAP = (118, 108, 104)         # taupe-grey knurled skirt
CAP_HI = (156, 146, 142)
CAP_LO = (84, 76, 74)
TOP_HI = (110, 102, 100)        # the darker cap on top
TOP_LO = (86, 80, 78)
POINTER = (250, 250, 248)     # thin white pointer line
PANEL_HI, PANEL_LO = (100, 94, 92), (84, 78, 76)   # the dark lower third
MESH = (176, 171, 166)
ART = (246, 240, 228)         # cream artwork
HID_BG_TOP, HID_BG_BOT = (96, 90, 88), (70, 65, 64)
HID_LINE = (214, 207, 196)
HID_TEXT = (246, 243, 236)
HID_HI = (150, 141, 136)
DIP_RED = (204, 52, 46)
DIP_RED_HI = (226, 82, 72)
DIP_RED_LO = (150, 30, 30)
SIDE = (126, 120, 116)        # enclosure side (DIP tab)
RED_LED = (255, 96, 64)
BG_TOP, BG_BOT = (38, 32, 30), (14, 12, 12)
W, HT = 1280, 628
SS = 4

# Geometry of the PEDAL / HIDDEN page: tools/face3d.py
FACE_X, HID_X, STRIP = face3d.FACE[0], face3d.HID[0], face3d.STRIP
PILL_DY = 22                  # MIDI page: value pill top, below the knob's bottom edge
VAL_H = 22


def cx_of(panel_x, col):
    return panel_x + STRIP // 2 + STRIP * col


def font(path, size):
    return ImageFont.truetype(path, size)


def rgba(rgb, a=255):
    return tuple(rgb) + (a,)


def argb(rgb, a=255):
    return "%02x%02x%02x%02x" % (a, rgb[0], rgb[1], rgb[2])


def mix(c1, c2, t):
    return tuple(int(round(c1[i] + (c2[i] - c1[i]) * t)) for i in range(3))


def tracked(d, xy, text, fnt, fill, track=1.5, anchor="mm"):
    """Text with letter spacing. anchor 'mm' = centred on xy."""
    widths = [d.textlength(ch, font=fnt) for ch in text]
    total = sum(widths) + track * (len(text) - 1)
    x = xy[0] - total / 2 if anchor[0] == "m" else (xy[0] - total if anchor[0] == "r" else xy[0])
    asc, desc = fnt.getmetrics()
    y = xy[1] - (asc + desc) / 2 + desc * 0.35 if anchor[1] == "m" else xy[1]
    for ch, w_ in zip(text, widths):
        d.text((x, y), ch, font=fnt, fill=fill)
        x += w_ + track
    return total


def text_width(text, fnt, track):
    tmp = ImageDraw.Draw(Image.new("RGBA", (4, 4)))
    return sum(tmp.textlength(ch, font=fnt) for ch in text) + track * (len(text) - 1)


def rotated_text(text, fnt, fill, track=1.5, pad=4):
    """Text rotated 90 degrees counter-clockwise (reads bottom to top), as an RGBA image."""
    tmp = ImageDraw.Draw(Image.new("RGBA", (4, 4)))
    widths = [tmp.textlength(ch, font=fnt) for ch in text]
    total = int(sum(widths) + track * (len(text) - 1)) + 2 * pad
    asc, desc = fnt.getmetrics()
    im = Image.new("RGBA", (total, asc + desc + 2 * pad), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    tracked(d, (pad, pad), text, fnt, fill, track, anchor="lt")
    return im.rotate(90, expand=True, resample=Image.BICUBIC)


def downsample(im, w, h):
    return im.resize((w, h), Image.LANCZOS)


def radial(size, inner, outer, centre=(0.5, 0.5), power=1.0):
    im = Image.new("RGB", (size, size))
    px = im.load()
    cx, cy = centre[0] * size, centre[1] * size
    r = size / 2
    for y in range(size):
        for x in range(size):
            t = min(1.0, math.hypot(x - cx, y - cy) / r) ** power
            px[x, y] = mix(inner, outer, t)
    return im


def linear(w, h, c1, c2, angle_deg=90):
    """Linear gradient; angle 90 = top to bottom, 0 = left to right."""
    im = Image.new("RGB", (w, h))
    px = im.load()
    a = math.radians(angle_deg)
    dx, dy = math.cos(a), math.sin(a)
    proj = [x * dx + y * dy for x, y in ((0, 0), (w, 0), (0, h), (w, h))]
    lo, hi = min(proj), max(proj)
    for y in range(h):
        for x in range(w):
            px[x, y] = mix(c1, c2, (x * dx + y * dy - lo) / (hi - lo))
    return im


def circle_mask(size, r, cx=None, cy=None):
    m = Image.new("L", (size, size), 0)
    cx = size / 2 if cx is None else cx
    cy = size / 2 if cy is None else cy
    ImageDraw.Draw(m).ellipse([cx - r, cy - r, cx + r, cy + r], fill=255)
    return m


# ------------------------------------------------------------------------------------------------------------------
# Hardware pieces
# ------------------------------------------------------------------------------------------------------------------
def knob_strip(size, frames=127, sweep=300.0, dark=False):
    """The pedal's knob: a white cap, knurled skirt and a navy pointer line, fixed top-left lighting."""
    big = size * SS
    base = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    sh = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    ImageDraw.Draw(sh).ellipse([big * 0.06, big * 0.10, big * 0.96, big * 1.0], fill=(20, 16, 14, 120 if not dark else 180))
    base = Image.alpha_composite(base, sh.filter(ImageFilter.GaussianBlur(big * 0.035)))
    rim_r = big * 0.46
    c, cy = big / 2, big * 0.48
    rim = linear(big, big, mix(CAP_HI, CAP, 0.3), CAP_LO, 55)
    base.paste(rim, (0, 0), circle_mask(big, rim_r, c, cy))
    d = ImageDraw.Draw(base)
    d.ellipse([c - rim_r, cy - rim_r, c + rim_r, cy + rim_r], outline=rgba(mix(CAP_LO, PRINT, 0.45), 220), width=int(SS * 1.2))
    for k in range(64):
        a = 2 * math.pi * k / 64
        r0, r1 = rim_r * 0.86, rim_r * 0.985
        col = (255, 255, 255, 70) if math.cos(a + 0.8) > 0 else (30, 24, 22, 70)
        d.line([(c + math.cos(a) * r0, cy + math.sin(a) * r0), (c + math.cos(a) * r1, cy + math.sin(a) * r1)], fill=col, width=SS)
    top_r = big * 0.355
    top = radial(big, TOP_HI, TOP_LO, centre=(0.40, 0.34), power=0.9)
    base.paste(top, (0, 0), circle_mask(big, top_r, c, cy))
    d = ImageDraw.Draw(base)
    d.ellipse([c - top_r, cy - top_r, c + top_r, cy + top_r], outline=rgba(CAP_LO, 170), width=int(SS * 1.0))
    d.arc([c - top_r - SS * 2, cy - top_r - SS * 2, c + top_r + SS * 2, cy + top_r + SS * 2], 200, 340, fill=(255, 255, 255, 140), width=SS * 2)
    strip = Image.new("RGBA", (size, size * frames), (0, 0, 0, 0))
    for fi in range(frames):
        v = fi / (frames - 1)
        ang = math.radians(-90 - sweep / 2 + sweep * v)
        im = base.copy()
        dd = ImageDraw.Draw(im)
        p0 = (c + math.cos(ang) * top_r * 0.10, cy + math.sin(ang) * top_r * 0.10)
        p1 = (c + math.cos(ang) * top_r * 0.95, cy + math.sin(ang) * top_r * 0.95)
        w_ = int(big * 0.034)
        dd.line([p0, p1], fill=rgba(POINTER), width=w_)
        for p in (p0, p1):
            dd.ellipse([p[0] - w_ / 2, p[1] - w_ / 2, p[0] + w_ / 2, p[1] + w_ / 2], fill=rgba(POINTER))
        strip.paste(downsample(im, size, size), (0, fi * size))
    return strip


def chrome(big, r, cx, cy, light=(245, 245, 248), dark=(120, 118, 124)):
    layer = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    g = linear(big, big, light, dark, 60)
    layer.paste(g, (0, 0), circle_mask(big, r, cx, cy))
    return layer


def hex_points(cx, cy, r, rot=0.0):
    return [(cx + r * math.cos(math.radians(60 * k + rot)), cy + r * math.sin(math.radians(60 * k + rot))) for k in range(6)]


def pill_button(text, on, w, h, colour):
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([SS, SS, w * SS - SS, h * SS - SS], radius=h * SS / 2 - SS,
                        fill=rgba(colour) if on else (255, 255, 255, 70), outline=rgba(colour), width=int(SS * 2))
    tracked(d, (w * SS / 2, h * SS / 2), text, font(FONT_SEMI, int(h * SS * 0.46)),
            ((255, 255, 255, 255) if sum(colour) < 500 else (44, 40, 38, 255)) if on else rgba(colour), track=SS * 1.2)
    return downsample(big, w, h)


def dip_switch(on, w, h):
    """One slot of a red dip switch bank: a dark recess with a white slider (ON = slider down, as MoodRing draws it)."""
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    bw, bh = w * SS, h * SS
    d.rounded_rectangle([0, 0, bw - 1, bh - 1], radius=SS * 4, fill=rgba(DIP_RED_LO))
    d.rounded_rectangle([SS * 2, SS * 2, bw - SS * 2, bh - SS * 2], radius=SS * 3, fill=(110, 18, 20, 255))
    sh = int(bh * 0.46)
    y0 = bh - SS * 3 - sh if on else SS * 3
    d.rounded_rectangle([SS * 4, y0 + SS * 2, bw - SS * 4, y0 + sh + SS * 2], radius=SS * 3, fill=(60, 8, 10, 160))
    d.rounded_rectangle([SS * 4, y0, bw - SS * 4, y0 + sh], radius=SS * 3, fill=(248, 246, 244, 255))
    for k in range(3):
        yy = y0 + sh * (0.35 + 0.15 * k)
        d.line([(SS * 8, yy), (bw - SS * 8, yy)], fill=(200, 196, 196, 255), width=SS)
    return downsample(big, w, h)


def enclosure(im, x0, y0, w, h, top, bot, outline, radius=30):
    """Rounded enclosure with a soft drop shadow and an edge highlight."""
    sh = Image.new("RGBA", im.size, (0, 0, 0, 0))
    ImageDraw.Draw(sh).rounded_rectangle([x0 + 3, y0 + 6, x0 + w + 3, y0 + h + 6], radius=radius, fill=(0, 0, 0, 130))
    im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(7)))
    body = linear(w, h, top, bot, 90).convert("RGBA")
    m = Image.new("L", (w, h), 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, w - 1, h - 1], radius=radius, fill=255)
    im.paste(body, (x0, y0), m)
    d = ImageDraw.Draw(im, "RGBA")
    d.rounded_rectangle([x0, y0, x0 + w - 1, y0 + h - 1], radius=radius, outline=rgba(outline, 200), width=2)
    d.rounded_rectangle([x0 + 3, y0 + 3, x0 + w - 4, y0 + h - 4], radius=radius - 3, outline=(255, 255, 255, 50), width=1)
    return m


# ------------------------------------------------------------------------------------------------------------------
# The PEDAL / HIDDEN page is the baked plate
# ------------------------------------------------------------------------------------------------------------------
def draw_pedal_tab():
    return CH.background()


# --- DIPS ---------------------------------------------------------------------------------------------------------
DIP_W, DIP_H, DIP_PITCH = 50, 104, 60
DIP_Y = 250
# the pedal's top edge, left to right: CONTROL (CC 61-68), then CUSTOMIZE (CC 71-78)
DIP_BANKS = [
    ("CONTROL", ["Ramp Size", "Ramp Error", "Ramp Sustain", "Ramp Texture", "Ramp Octave", "Bounce", "Sweep", "Polarity"],
     ["SIZE", "ERROR", "SUSTAIN", "TEXTURE", "OCTAVE", "BOUNCE", "SWEEP", "POLARITY"]),
    ("CUSTOMIZE", ["Miso", "Spread", "Latch", "Sidechain", "Duck", "Reverse", "Half Speed", "Manual"],
     ["MISO", "SPREAD", "LATCH", "SIDECHAIN", "DUCK", "REVERSE", "1/2 SPEED", "MANUAL"]),
]
BLOCK_W = 8 * DIP_PITCH + 22
BLOCK_X = [(W - 2 * BLOCK_W - 56) // 2, (W - 2 * BLOCK_W - 56) // 2 + BLOCK_W + 56]


def dip_x(bank, k):
    return BLOCK_X[bank] + 11 + k * DIP_PITCH + (DIP_PITCH - DIP_W) // 2


DIP_NOTES = [
    ("SIZE ... OCTAVE", "Knobs that ramp / follow expression (speed: RAMP SPEED, MIDI tab)"),
    ("BOUNCE", "On: continuous motion. Off: one ramp when the pedal is engaged"),
    ("SWEEP", "B: the knob sets the top of the range.  T: the knob sets the bottom"),
    ("POLARITY", "Ramp / expression direction (F forward, R reverse)"),
    ("MISO", "Mono in, stereo out"),
    ("SPREAD", "Stereo processing: errors land on one side or the other, plus a widening"),
    ("LATCH", "Footswitch hold: momentary / latching. Our touch buttons always latch; saved only"),
    ("SIDECHAIN", "FREEZE dips whenever GLITCH resets (SIZE's clock when GLITCH is off)"),
    ("DUCK", "Both channels dip while you play (DUCK DEPTH sets how far)"),
    ("REVERSE", "GLITCH plays backwards"),
    ("1/2 SPEED", "GLITCH records at half the rate: twice the SIZE, a little lo-fi"),
    ("MANUAL", "No dynamics: tap a footswitch (or RETRIG) to sample; the lock buttons hold"),
]


def draw_dips_tab():
    im = Image.new("RGBA", (W, HT), (0, 0, 0, 255))
    im.alpha_composite(linear(W, HT, mix(SIDE, (0, 0, 0), 0.05), mix(SIDE, (0, 0, 0), 0.45), 90).convert("RGBA"))
    d = ImageDraw.Draw(im, "RGBA")
    tracked(d, (W / 2, 28), "DIP SWITCHES", font(FONT_SEMI, 24), (240, 246, 255, 255), track=4)
    tracked(d, (W / 2, 52), "THE PEDAL'S TOP EDGE  -  SAVED WITH EACH PRESET", font(FONT_MED, 14), (230, 240, 255, 190), track=2)
    lab = font(FONT_SEMI, 17)
    for b, (bank, _, legends) in enumerate(DIP_BANKS):
        bx = BLOCK_X[b]
        sh = Image.new("RGBA", im.size, (0, 0, 0, 0))
        ImageDraw.Draw(sh).rounded_rectangle([bx + 4, DIP_Y - 18 + 8, bx + BLOCK_W + 4, DIP_Y + DIP_H + 40 + 8], radius=8, fill=(0, 0, 20, 140))
        im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(6)))
        body = linear(BLOCK_W, DIP_H + 58, DIP_RED_HI, DIP_RED, 90).convert("RGBA")
        m = Image.new("L", body.size, 0)
        ImageDraw.Draw(m).rounded_rectangle([0, 0, body.size[0] - 1, body.size[1] - 1], radius=8, fill=255)
        im.paste(body, (bx, DIP_Y - 18), m)
        d = ImageDraw.Draw(im, "RGBA")
        d.rounded_rectangle([bx, DIP_Y - 18, bx + BLOCK_W - 1, DIP_Y + DIP_H + 39], radius=8, outline=rgba(DIP_RED_LO), width=2)
        for k in range(8):
            x = dip_x(b, k)
            tracked(d, (x + DIP_W / 2, DIP_Y - 8), str(k + 1), font(FONT_SEMI, 14), (255, 225, 220, 230), track=0)
            col = (246, 250, 255)
            t = rotated_text(legends[k], lab, rgba(col), track=1.4)
            im.alpha_composite(t, (int(x + DIP_W / 2 - t.width / 2), DIP_Y - 26 - t.height))
        tracked(d, (bx + BLOCK_W / 2, DIP_Y + DIP_H + 22), "ON", font(FONT_SEMI, 13), (255, 225, 220, 220), track=3)
        d.text((bx - 40, DIP_Y + 4), "OFF", font=font(FONT_SEMI, 15), fill=(240, 246, 255, 255))
        d.text((bx - 34, DIP_Y + DIP_H - 22), "ON", font=font(FONT_SEMI, 15), fill=(240, 246, 255, 255))
        yy = DIP_Y + DIP_H + 58
        d.line([(bx + 10, yy), (bx + BLOCK_W - 10, yy)], fill=(240, 246, 255, 200), width=2)
        tracked(d, (bx + BLOCK_W / 2, yy + 18), bank, font(FONT_SEMI, 18), (240, 246, 255, 255), track=4)
        marks = {"CONTROL": ((6, "B / T"), (7, "F / R")), "CUSTOMIZE": ()}[bank]
        for k, txt in marks:
            tracked(d, (dip_x(b, k) + DIP_W / 2, DIP_Y + DIP_H + 44), txt, font(FONT_SEMI, 12), (255, 225, 220, 255), track=1)
    nf, bf = font(FONT_MED, 15), font(FONT_SEMI, 15)
    y0 = DIP_Y + DIP_H + 104
    for i, (k, txt) in enumerate(DIP_NOTES):
        col, row = i // 6, i % 6
        x = 30 + col * 624
        y = y0 + row * 21
        d.text((x, y), k, font=bf, fill=(240, 246, 255, 255))
        d.text((x + 126, y), txt, font=nf, fill=(232, 240, 252, 220))
    return im


# --- MIDI ---------------------------------------------------------------------------------------------------------
MIDI_ROW_Y = 150
MIDI_X = [150, 380, 610]
MIDI_KNOB = 84


def draw_midi_tab():
    im = Image.new("RGBA", (W, HT), (0, 0, 0, 255))
    im.alpha_composite(linear(W, HT, BG_TOP, BG_BOT, 90).convert("RGBA"))
    enclosure(im, 10, 6, 740, HT - 12, BODY_HI, BODY_LO, PRINT_SOFT)
    enclosure(im, 768, 6, 502, HT - 12, HID_BG_TOP, HID_BG_BOT, HID_LINE)
    d = ImageDraw.Draw(im, "RGBA")
    tracked(d, (380, 30), "MIDI  &  RAMP  &  TEMPO", font(FONT_SEMI, 22), rgba(PRINT), track=4)
    lab = font(FONT_SEMI, 18)
    for x, n in zip(MIDI_X, ("EXPRESSION", "RAMP SPEED", "MIDI CH")):
        tracked(d, (x, MIDI_ROW_Y + 54), n, lab, rgba(PRINT), track=1.5)
    d.rounded_rectangle([24, 92, 736, 264], radius=22, outline=rgba(PRINT_SOFT, 200), width=2)
    cap = font(FONT_SEMI, 16)
    for (x, y, t) in ((150, 300, "RAMPING"), (150, 388, "EXPRESSION SOURCE"), (520, 300, "SAVE PRESET SLOT"),
                      (150, 474, "TEMPO"), (520, 474, "RESAMPLE NOW")):
        tracked(d, (x, y), t, cap, rgba(PRINT), track=2)
    tiny = font(FONT_MED, 13)
    notes = ["Ramping runs whenever a CONTROL dip picks a knob; Stop freezes the ramp where it is.",
             "Exp On: EXPRESSION moves the CONTROL-dip knobs (no dips on: it is the MIX). Sync: SIZE picks a note value of the MPC tempo.",
             "TAP sets a tempo for SYNC when the MPC is stopped. Save stores the current settings in the preset toggle's L or R slot."]
    for i, t in enumerate(notes):
        d.text((26, 556 + i * 19), t, font=tiny, fill=rgba(PRINT))
    tracked(d, (1019, 30), "STUTTERZ  CC MAP", font(FONT_SEMI, 20), rgba(HID_TEXT), track=3)
    tracked(d, (1019, 50), "MIDI CH 2 BY DEFAULT  -  VALUE = PLUGIN VALUE", font(FONT_MED, 12), rgba(HID_LINE, 200), track=1.5)
    rows = [("14", "SIZE"), ("15", "MIX"), ("16", "OCTAVE"), ("17", "ERROR"), ("18", "SUSTAIN"), ("19", "TEXTURE"),
            ("20", "RAMP SPEED"), ("21", "TYPE 1/2/3"), ("22", "FADE 1/2/3"), ("23", "ANIMATE 1/2/3"),
            ("24", "SENSITIVITY"), ("25", "BALANCE"), ("26", "DUCK DEPTH"), ("27", "ERROR BLEND"), ("28", "USER FADE"),
            ("29", "EQ"), ("31-33", "ROUTING x3"), ("51", "CLOCK FOLLOW"), ("52", "RAMPING"), ("57", "DRY KILL"),
            ("58", "TRAILS"), ("61-68", "CONTROL dips"), ("71-78", "CUSTOMIZE dips"), ("100", "EXPRESSION"),
            ("102", "FREEZE switch"), ("103", "GLITCH switch"), ("105 106", "GLITCH / FREEZE hold"), ("108 109", "RETRIGGER"),
            ("PC", "1 = R, 2 = L slot")]
    cf, nf = font(FONT_SEMI, 15), font(FONT_MED, 15)
    for i, (c, n) in enumerate(rows):
        col, row = i // 15, i % 15
        x = 786 + col * 244
        y = 70 + row * 36
        d.rounded_rectangle([x, y, x + 62, y + 26], radius=6, fill=(30, 26, 25, 110))
        tracked(d, (x + 31, y + 13), c, cf, rgba(HID_TEXT), track=0.3)
        d.text((x + 70, y + 4), n, font=nf, fill=rgba(HID_TEXT, 230))
    return im


# ------------------------------------------------------------------------------------------------------------------
# Layout table: every live control, shared by TUI.json and the previews
# ------------------------------------------------------------------------------------------------------------------
def face_widgets():
    """PEDAL / HIDDEN tabs (same screen), in FLAT page positions: tools/face3d.py builds the 3D scene from this table and
    skin.place() moves every control to where it landed on the baked page."""
    F, wg = face3d, []

    def knob(p, x, y, size, dy):
        wg.append(dict(kind="knob", param=p, cx=x, cy=y, wy=y + dy, size=size, style="taupe", ww=F.WIN_W, wh=F.WIN_H))

    def toggle(p, x, y, texts, img, places, fg, hi, on_fg=(255, 255, 255), s=1.0, size=17.0, track=.4):
        """A bat toggle and its printed choices (touch one to select it; drag the lever too)."""
        wg.append(dict(kind="lever", param=p, cx=x, cy=y, pos=(-1, 0, 1), s=s, frames=3))
        for k, (t, (dx, ly, w)) in enumerate(zip(texts, places)):
            h = 24 if len(t) == 1 else 28
            wg.append(dict(kind="legend", param=p, idx=k, n=3, x=x + dx - w // 2, y=ly - h // 2, w=w, h=h, img="%s_%d" % (img, k), text=t,
                           fg=fg, hi=hi, on_fg=on_fg, size=size, track=track))

    face_knobs = (("Size", "Error"), ("Mix", "Sustain"), ("Octave", "Texture"))
    hid_knobs = (("Sensitivity", "Error Blend"), ("Balance", "User Fade"), ("Duck Depth", "EQ"))
    for col in range(3):
        for r, ky in enumerate((F.K1Y, F.K2Y)):
            knob(face_knobs[col][r], cx_of(FACE_X, col), ky, F.KNOB, F.WIN_DY)
            knob(hid_knobs[col][r], cx_of(HID_X, col), ky, F.HKNOB, F.HWIN_DY)
    for col, (p, words) in enumerate((("Type", F.TYPE), ("Fade", F.FADE), ("Animate", F.ANIMATE))):
        toggle(p, cx_of(FACE_X, col), F.TOG_Y, words, "lg_f%d" % col, [(dx, F.LEG_Y, w) for dx, w in F.rows(col)], F.PRINT, F.PRINT,
               s=F.TOG_S, size=(F.TYPE_FONT[0], 17.0, 16.5)[col], track=(F.TYPE_FONT[1], .4, 0)[col])
    toggle("Preset", cx_of(FACE_X, 1), F.PRE_Y, ("L", "LIVE", "R"), "lg_preset",
           [(-56, F.PRE_Y, 28), (0, F.PRE_Y - 41, 60), (56, F.PRE_Y, 28)], F.CREAM, F.HLINE, (44, 38, 36), s=0.8)
    # footswitches + LEDs (the skin draws the LEDs straight from the footswitch parameters) and the lock buttons
    for col, p, lk in ((0, "Glitch", "Glitch Lock"), (2, "Freeze", "Freeze Lock")):
        x = cx_of(FACE_X, col)
        wg.append(dict(kind="led", param=p, cx=x, cy=F.LED_Y, colors=[RED_LED], frames=2, strip="led_%s.png" % p.lower()))      # first: its glow must not cover LOCK's taps
        wg.append(dict(kind="button", param=lk, cx=x, cy=F.WORD_Y - 1, w=78, h=28, text="LOCK", sizes=[18], lit=(255, 214, 160), color=(112, 102, 97),
                       ink=F.CREAM, ink_on=(44, 34, 28), on="pill_lock%d_on.png" % col, off="pill_lock%d_off.png" % col))
        wg.append(dict(kind="stomp", param=p, cx=x, cy=F.FS_Y, size=F.FS))
    # hidden: routing toggles under TYPE / FADE / ANIMATE
    for col, (p, pre) in enumerate((("Error Route", "er"), ("Sustain Route", "sr"), ("Fx Route", "fr"))):
        toggle(p, cx_of(HID_X, col), F.TOG_Y, F.ROUTES, "lg_" + pre, [(dx, F.LEG_Y - 8, w) for dx, w in F.row(F.ROUTES, 16.5, .1, 5, 0, (3, 0, -3)[col])],
               F.HLINE, F.HLINE, (44, 38, 36), s=F.TOG_S, size=16.5, track=.1)
    # hidden bottom row: DRY KILL, TRAILS (power-up gestures on the pedal), LEVEL (ours)
    for col, p, lines, lit, img in ((0, "Dry Kill", ["DRY", "KILL"], (255, 190, 100), "btn_dk"), (2, "Trails", ["TRAILS"], (150, 200, 255), "btn_tr")):
        wg.append(dict(kind="button", param=p, cx=cx_of(HID_X, col), cy=F.KEY_Y, size=86, lines=lines, sizes=[20 if len(lines) > 1 else 18.5] * len(lines), lit=lit,
                       ink=F.HTEXT, ink_on=(34, 26, 22), on=img + "_on.png", off=img + "_off.png"))
    knob("Level", cx_of(HID_X, 1), F.LV_Y, F.LEVEL_KNOB, 87)
    return wg


def dips_widgets():
    wg = []
    for b, (_, params, _) in enumerate(DIP_BANKS):
        for k, p in enumerate(params):
            wg.append(dict(kind="dip", param=p, x=dip_x(b, k), y=DIP_Y, w=DIP_W, h=DIP_H))
    return wg


def midi_widgets():
    wg = []
    for x, p in zip(MIDI_X, ("Expression", "Ramp Speed", "MIDI Ch")):
        wg.append(dict(kind="knob", param=p, cx=x, cy=MIDI_ROW_Y, size=MIDI_KNOB, strip="knob_mid.png", pill=PILL_DY + 14, pw=96,
                       vcol=PRINT))
    for k, t in enumerate(("STOP", "RUN")):
        wg.append(dict(kind="pill", param="Ramping", idx=k, n=2, x=40 + k * 112, y=322, w=104, h=40, img="pill_ramping_%d" % k, text=t))
    wg.append(dict(kind="pill", param="Exp Active", idx=1, n=1, x=96, y=410, w=104, h=40, img="pill_exp", text="EXP ON"))
    wg.append(dict(kind="pill", param="Save Left", idx=1, n=1, x=420, y=322, w=96, h=44, img="pill_savel", text="SAVE L"))
    wg.append(dict(kind="pill", param="Save Right", idx=1, n=1, x=526, y=322, w=96, h=44, img="pill_saver", text="SAVE R"))
    wg.append(dict(kind="pill", param="Sync", idx=1, n=1, x=40, y=496, w=112, h=40, img="pill_sync", text="SYNC MPC"))
    wg.append(dict(kind="pill", param="Tap", idx=1, n=1, x=162, y=496, w=84, h=40, img="pill_tap", text="TAP"))
    wg.append(dict(kind="pill", param="Retrig G", idx=1, n=1, x=420, y=496, w=96, h=44, img="pill_rg", text="GLITCH"))
    wg.append(dict(kind="pill", param="Retrig F", idx=1, n=1, x=526, y=496, w=96, h=44, img="pill_rf", text="FREEZE"))
    return wg


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
FONT_NAME = "Titillium Web"


def label(kind, colour, height, just="horizontallyCentred verticallyCentred", style="SemiBold", text=None, handle="Data"):
    pairs = [("version", 1),
             ("textStyle", obj(("version", 1),
                               ("font", obj(("version", 1), ("name", FONT_NAME), ("style", style), ("height", float(height)))),
                               ("colour", colour), ("justification", just), ("case", "Original"))),
             ("type", kind), ("handleName", handle)]
    if text is not None:
        pairs.append(("text", text))
    return Obj(pairs)


def focus_child(w, h, accent=(255, 255, 255)):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "18ffffff"), ("outlineColour", argb(accent)),
                                       ("backgroundInset", 2.0), ("outlineThickness", 1.0)),
                 "0 0 %d %d" % (w, h), "No", "Show", "WhenFocussed")


def acts(overlay, qlink=True, double_click=True):
    a = []
    if qlink:
        a.append(action("Mouse Down", "Q-Link", "Data", ""))
    if double_click:
        a.append(action("Double Click", "Show Overlay", "Data", overlay))
    a.append(action("Enter Pressed", "Show Overlay", "Data", overlay))
    return a


def knob_cell_def(strip, size, vcol, pill_dy, pw):
    """Knob + value readout. The cell is the knob plus a strip below it (the printed name is in the background)."""
    w = max(size + 40, 150)
    h = size + pill_dy + VAL_H
    kx = (w - size) // 2
    children = [focus_child(w, h),
                entry("knob", "Knob", knob_filmstrip_data(strip, 127), "%d 0 %d %d" % (kx, size, size), "No", "Show", "Always"),
                entry("value", "Label", label("Value", argb(vcol), 21.0), "%d %d %d %d" % ((w - pw) // 2, size + pill_dy - 1, pw, VAL_H),
                      "No", "Show", "Always")]
    return component_definition(acts("knob overlay"), children, "00000000"), w, h


cell_defs_size = {}


def cell_name(wd):
    return "knob_%s_%d_%d_%d" % (wd["strip"].split(".")[0], wd["size"], wd["pill"], wd["pw"]) + ("_dark" if wd["vcol"] == HID_TEXT else "")


def build_tui(widgets_by_tab, cell_defs):
    defs = list(cell_defs.items())
    bgc = "ff1c1816"
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), bgc)))
    defs.append(("menu overlay", overlay_component("MenuOverlay", menu_overlay_data(), bgc)))

    def children_for(widgets):
        ch = []
        for wd in widgets:
            p = wd["param"]
            remap = [("Data", H(p))]
            k = wd["kind"]
            if skin.baked(wd):
                ch.append(skin.entry_for(wd, H, remap))
            elif k == "knob":
                name = cell_name(wd)
                cw, chh = cell_defs_size[name]
                ch.append(entry(p, name, obj(("version", 1), ("handleName", "Data")),
                                "%d %d %d %d" % (wd["cx"] - cw // 2, wd["cy"] - wd["size"] // 2, cw, chh), "Yes", "Hide", "Always", remap=remap))
            elif k in ("legend", "pill"):
                bid, n = (wd["idx"], wd["n"]) if wd["n"] > 1 else (1, 1)
                ch.append(entry("%s %d" % (p, wd["idx"]), "Button", button_data(wd["img"] + "_on.png", wd["img"] + "_off.png", bid, n),
                                "%d %d %d %d" % (wd["x"], wd["y"], wd["w"], wd["h"]), "No", "Hide", "Always", remap=remap))
            elif k == "dip":
                ch.append(entry(p, "Button", button_data("dip_on.png", "dip_off.png", 1, 1),
                                "%d %d %d %d" % (wd["x"], wd["y"], wd["w"], wd["h"]), "No", "Hide", "Always", remap=remap))
        return ch

    tabs = []
    face = widgets_by_tab["face"]
    specs = [("PEDAL", 0, "bg_pedal.png", face, [skin.qrect(face, c, ch=CH) for c in FACE_COLS]),
             ("HIDDEN", 1, "bg_pedal.png", face, [skin.qrect(face, c, ch=CH) for c in HID_COLS]),
             ("DIPS", 2, "bg_dips.png", widgets_by_tab["dips"], [dip_qrect(g) for g in range(4)]),
             ("MIDI", 3, "bg_midi.png", widgets_by_tab["midi"], [midi_qrect()])]
    for name, fk, bg, widgets, rects in specs:
        tabs.append(obj(("version", 1), ("tabName", name), ("fnKeyIndex", fk), ("fnKeySubIndex", 0),
                        ("componentDefinition", component_definition([], children_for(widgets), "ff1c1816", bg_image=bg)),
                        ("qlinkBoundsData", rects)))
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    tabs.append(obj(("version", 1), ("tabName", "BENT"), ("fnKeyIndex", 4), ("fnKeySubIndex", 0),
                    ("componentDefinition", component_definition([], bchildren, "ff1c1816", bg_image="bg_bent.png")),
                    ("qlinkBoundsData", brects)))
    replacements = []
    for n, ch in CHOICES.items():
        replacements.append(obj(("key", H(n)), ("value", list(ch))))
    for n in BOOLS:
        replacements.append(obj(("key", H(n)), ("value", ["Off", "On"])))
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    return obj(("pageData", page))


FACE_COLS = [["Size", "Error", "Type", "Glitch"], ["Mix", "Sustain", "Fade", "Preset"], ["Octave", "Texture", "Animate", "Freeze"]]
HID_COLS = [["Sensitivity", "Error Blend", "Error Route", "Dry Kill"], ["Balance", "User Fade", "Sustain Route", "Level"],
            ["Duck Depth", "EQ", "Fx Route", "Trails"]]


def dip_qrect(g):
    b, k0 = g // 2, (g % 2) * 4
    x0 = dip_x(b, k0) - 6
    x1 = dip_x(b, k0 + 3) + DIP_W + 6
    return "%d %d %d %d" % (x0, DIP_Y - 6, x1 - x0, DIP_H + 12)


def midi_qrect():
    return "%d %d %d %d" % (MIDI_X[0] - 100, MIDI_ROW_Y - 52, MIDI_X[2] - MIDI_X[0] + 200, 160)


def build_qlinks():
    def qmap(groups):
        m = {}
        for c, params in enumerate(groups):
            for r, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    dips = [DIP_BANKS[0][1][0:4], DIP_BANKS[0][1][4:8], DIP_BANKS[1][1][0:4], DIP_BANKS[1][1][4:8]]

    def qmap_rows(rows):
        m = {}
        for r, params in enumerate(rows):
            for c, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    entries = [obj(("Tab", 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(FACE_COLS))),
               obj(("Tab", 2), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(HID_COLS))),
               obj(("Tab", 3), ("SubTab", 1), ("Bank Direction", "RowTopDown"), ("Q-Links", qmap_rows(dips))),
               obj(("Tab", 4), ("SubTab", 1), ("Bank Direction", "RowTopDown"),
                   ("Q-Links", qmap_rows([["Expression", "Ramp Speed", "MIDI Ch", "Ramping"]]))),
               obj(("Tab", 5), ("SubTab", 1), ("Bank Direction", "Column"),
                   ("Q-Links", qmap(bent_spec.qlink_columns(bent_spec.SPEC))))]
    prog = qmap([["Size", "Error", "Sustain", "Mix"], ["Octave", "Texture", "Sensitivity", "Balance"],
                 ["Duck Depth", "EQ", "Level", "Ramp Speed"], ["Type", "Fade", "Animate", "Expression"]])
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))),
               ("Program Mode Q-Links", prog))


# ------------------------------------------------------------------------------------------------------------------
# Previews
# ------------------------------------------------------------------------------------------------------------------
DEMO = {"Level": 64, "Size": 70, "Error": 36, "Type": 1, "Glitch": 1, "Mix": 64, "Sustain": 90, "Fade": 2, "Preset": 1,
        "Octave": 64, "Texture": 64, "Animate": 1, "Freeze": 1, "Sensitivity": 64, "Error Blend": 0, "Error Route": 1,
        "Balance": 64, "User Fade": 64, "Sustain Route": 1, "Duck Depth": 64, "EQ": 64, "Fx Route": 1, "Ramp Texture": 1,
        "Bounce": 1, "Spread": 1, "Sidechain": 1, "Ramping": 1, "Expression": 0, "Exp Active": 0, "MIDI Ch": 2, "Sync": 1,
        "Ramp Speed": 64}
KNOB_RANGE = {"MIDI Ch": (1, 16)}
DEMO_TEXT = {"Level": "+0.0 dB", "Size": "214 ms", "Error": "28 %", "Mix": "50 %", "Sustain": "x11.0", "Octave": "Off",
             "Texture": "Off", "Sensitivity": "-40 dB", "Error Blend": "0 %", "Balance": "Even", "User Fade": "x0.12",
             "Duck Depth": "50 %", "EQ": "Flat", "Ramp Speed": "1.4 s", "Expression": "0", "MIDI Ch": "2"}


def norm_of(p):
    v = DEMO.get(p, 0)
    if p in CHOICES:
        return v / max(1, len(CHOICES[p]) - 1)
    if p in BOOLS:
        return float(v)
    lo, hi = KNOB_RANGE.get(p, (0, 127))
    return (v - lo) / (hi - lo)


def frame(img, k, frames):
    hh = img.height // frames
    return img.crop((0, k * hh, img.width, (k + 1) * hh))


def render_preview(bg, widgets, assets, qrect=None):
    im = bg.copy()
    d = ImageDraw.Draw(im, "RGBA")
    vf = font(FONT_SEMI, 17)
    for wd in widgets:
        p, k = wd["param"], wd["kind"]
        if skin.baked(wd):
            skin.preview(im, wd, assets, norm_of, DEMO_TEXT.get(p, str(DEMO.get(p, ""))), font(FONT_SEMI, 21), VALUE_COL)
        elif k == "knob":
            s = wd["size"]
            fi = int(round(norm_of(p) * 126))
            im.alpha_composite(frame(assets[wd["strip"]], fi, 127), (wd["cx"] - s // 2, wd["cy"] - s // 2))
            py_ = wd["cy"] - s // 2 + s + wd["pill"]
            tracked(d, (wd["cx"], py_ + VAL_H / 2), DEMO_TEXT.get(p, str(DEMO.get(p, ""))), vf, rgba(wd["vcol"]), track=0.5)
        elif k in ("legend", "pill"):
            if wd["n"] > 1:
                on = int(round(norm_of(p) * (wd["n"] - 1))) == wd["idx"]
            else:
                on = norm_of(p) >= 0.5
            im.alpha_composite(assets[wd["img"] + ("_on.png" if on else "_off.png")], (wd["x"], wd["y"]))
        elif k == "dip":
            im.alpha_composite(assets["dip_on.png" if DEMO.get(p, 0) else "dip_off.png"], (wd["x"], wd["y"]))
    if qrect:
        x, y, w, h = map(int, qrect.split())
        d.rounded_rectangle([x, y, x + w, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


# ------------------------------------------------------------------------------------------------------------------
def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        for i, (a, b) in enumerate(zip(names, PARAMS)):
            if a != b:
                sys.exit('make_skin: parameter %d is "%s", the skin expects "%s"' % (i, a, b))
        sys.exit("make_skin: the plugin has %d parameters, the skin expects %d" % (len(names), len(PARAMS)))
    for p in params:
        if p["name"] in CHOICES and p.get("choices") and p["choices"] != CHOICES[p["name"]]:
            sys.exit("make_skin: choices of %s differ: %s" % (p["name"], p["choices"]))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--scene", help="only write the 3D scene for tools/stomp3d/bake.py into this folder")
    ap.add_argument("--marker-font", default="sedgwick", help="sedgwick (ships) or a path to a font for mock-ups only")
    a = ap.parse_args()
    if a.marker_font != "sedgwick":
        bent_board.set_marker_font("slopdogz", a.marker_font)
    check_params(a.params)
    if a.scene:
        face3d.build(face_widgets()).export(a.scene)
        return
    global CH
    CH = stomp3d.Chassis(CHASSIS)
    face = skin.place(CH, face_widgets())
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    save("knob_mid.png", knob_strip(MIDI_KNOB))
    skin.save_parts(CH, face, save, {"taupe": dict(color=(255, 253, 248), width=4.4, edge=(40, 34, 32, 170))}, FONT_SEMI)
    for wd in midi_widgets():
        if wd["kind"] == "pill":
            momentary = wd["param"] in ("Save Left", "Save Right", "Tap", "Retrig G", "Retrig F")
            save(wd["img"] + "_on.png", pill_button(wd["text"], not momentary, wd["w"], wd["h"], PRINT))
            save(wd["img"] + "_off.png", pill_button(wd["text"], False, wd["w"], wd["h"], PRINT))
    save("dip_on.png", dip_switch(True, DIP_W, DIP_H))
    save("dip_off.png", dip_switch(False, DIP_W, DIP_H))

    def pill_img(pw, rgba_):
        big = Image.new("RGBA", (pw * SS, VAL_H * SS), (0, 0, 0, 0))
        ImageDraw.Draw(big).rounded_rectangle([0, 0, pw * SS - 1, VAL_H * SS - 1], radius=VAL_H * SS // 2, fill=rgba_)
        return downsample(big, pw, VAL_H)

    bg_pedal = draw_pedal_tab()
    bg_dips, bg_midi = draw_dips_tab(), draw_midi_tab()
    # Value pills are printed into the backgrounds (an Image widget under the value label was not drawn on the MPC)
    for bg, widgets in ((bg_midi, midi_widgets()),):
        for wd in widgets:
            if wd["kind"] == "knob":
                dark = wd["vcol"] == HID_TEXT
                pill = pill_img(wd["pw"], (255, 255, 255, 26) if dark else (255, 255, 255, 110))
                bg.alpha_composite(pill, (wd["cx"] - wd["pw"] // 2, wd["cy"] - wd["size"] // 2 + wd["size"] + wd["pill"]))
    for n, im in (("bg_pedal.png", bg_pedal), ("bg_dips.png", bg_dips), ("bg_midi.png", bg_midi)):
        im.convert("RGB").save(os.path.join(a.out, n), optimize=True)

    # BENT page: the circuit-bent board (tools/bent_board.py + tools/bent_spec.py)
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)

    cell_defs = {}
    for wd in midi_widgets():
        if wd["kind"] == "knob":
            name = cell_name(wd)
            if name not in cell_defs:
                cd, cw, chh = knob_cell_def(wd["strip"], wd["size"], wd["vcol"], wd["pill"], wd["pw"])
                cell_defs[name] = cd
                cell_defs_size[name] = (cw, chh)
    cell_defs.update(skin.defs(face, VALUE_COL))
    tui = build_tui({"face": face, "dips": dips_widgets(), "midi": midi_widgets()}, cell_defs)
    with open(os.path.join(a.out, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(tui) + "\n")
    with open(os.path.join(a.out, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_qlinks()) + "\n")

    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        for name, bg, wg, qr in (("PEDAL (clean)", bg_pedal, face, None), ("PEDAL", bg_pedal, face, skin.qrect(face, FACE_COLS[0], ch=CH)),
                                 ("HIDDEN", bg_pedal, face, skin.qrect(face, HID_COLS[1], ch=CH)),
                                 ("DIPS", bg_dips, dips_widgets(), dip_qrect(0)),
                                 ("MIDI", bg_midi, midi_widgets(), midi_qrect())):
            render_preview(bg, wg, assets, qr).convert("RGB").save(os.path.join(a.preview, "Stutterz - %s.png" % name))
        bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO).convert("RGB").save(
            os.path.join(a.preview, "Stutterz - BENT.png"))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
