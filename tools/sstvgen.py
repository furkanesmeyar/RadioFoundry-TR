#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# Copyright (c) 2026 Furkan Esmeyar TA1XF
"""Make SSTV audio from a picture (docs/spec/sstv.md): to test Tools > SSTV, play it into a radio that transmits FM
next to the one listening, or feed it to the simulator (uiSim's sstvwav: step).

    tools/sstvgen.py OUT.wav [--image PIC.png] [--mode martin1] [--rate 44100]

Without --image the picture is a test card (color bars over a gray ramp over a color ramp); --image needs Pillow. The
picture is scaled to the mode's size. Modes: robot36 robot72 martin1 martin2 scottie1 scottie2 scottiedx pd50 pd90
pd120 pd180.
"""
import argparse
import math
import struct
import sys
import wave

# name: (VIS code, width, lines)
MODES = {
    "robot36": (8, 320, 240), "robot72": (12, 320, 240), "martin1": (44, 320, 256), "martin2": (40, 320, 256),
    "scottie1": (60, 320, 256), "scottie2": (56, 320, 256), "scottiedx": (76, 320, 256),
    "pd50": (93, 320, 256), "pd90": (99, 320, 256), "pd120": (95, 640, 496), "pd180": (96, 640, 496),
}
MARTIN_CH = {"martin1": 146432, "martin2": 73216}
SCOTTIE_CH = {"scottie1": 138240, "scottie2": 88064, "scottiedx": 345600}
PD_CH = {"pd50": 91520, "pd90": 170240, "pd120": 121600, "pd180": 183040}


class Tx:
    def __init__(self, rate):
        self.rate = rate
        self.t_us = 0.0
        self.n = 0
        self.phase = 0.0
        self.out = bytearray()

    def tone(self, hz, us):
        end = self.t_us + us
        step = 2 * math.pi * hz / self.rate
        while self.n / self.rate * 1e6 < end:
            self.phase += step
            v = int(0.6 * 32767 * math.sin(self.phase)) if hz > 0 else 0
            self.out += struct.pack("<h", v)
            self.n += 1
        self.t_us = end

    def scan(self, values, us):
        for v in values:
            self.tone(1500 + 800 * max(0.0, min(1.0, v)), us / len(values))


def vis(tx, code):
    tx.tone(1900, 300000)
    tx.tone(1200, 10000)
    tx.tone(1900, 300000)
    tx.tone(1200, 30000)
    ones = 0
    for b in range(7):
        one = (code >> b) & 1
        ones += one
        tx.tone(1100 if one else 1300, 30000)
    tx.tone(1100 if ones & 1 else 1300, 30000)
    tx.tone(1200, 30000)


def test_card(w, h):
    bars = [(1, 1, 1), (1, 1, 0), (0, 1, 1), (0, 1, 0), (1, 0, 1), (1, 0, 0), (0, 0, 1), (0, 0, 0)]
    pic = []
    for y in range(h):
        v = (y + 0.5) / h
        row = []
        for x in range(w):
            u = (x + 0.5) / w
            if v < 1 / 3:
                c = bars[min(7, int(u * 8))]
                row.append(tuple(0.05 + 0.9 * k for k in c))
            elif v < 2 / 3:
                row.append((u, u, u))
            else:
                row.append((u, 1 - u, (v - 2 / 3) * 3))
        pic.append(row)
    return pic


def load(path, w, h):
    try:
        from PIL import Image
    except ImportError:
        sys.exit("sstvgen: --image needs Pillow (pip install pillow)")
    im = Image.open(path).convert("RGB").resize((w, h))
    px = im.load()
    return [[tuple(c / 255 for c in px[x, y]) for x in range(w)] for y in range(h)]


def ycc(c):
    r, g, b = c
    y = 0.299 * r + 0.587 * g + 0.114 * b
    return y, 0.5 + (-0.168736 * r - 0.331264 * g + 0.5 * b), 0.5 + (0.5 * r - 0.418688 * g - 0.081312 * b)


def send(tx, mode, pic):
    code, w, lines = MODES[mode]
    vis(tx, code)
    if mode.startswith("robot"):
        for y in range(lines):
            row = [ycc(c) for c in pic[y]]
            tx.tone(1200, 9000)
            tx.tone(1500, 3000)
            tx.scan([c[0] for c in row], 88000 if mode == "robot36" else 138000)
            half = lambda k, rows: [sum(r[x][k] for r in rows) / len(rows) for x in range(0, w, 2)]
            if mode == "robot36":
                pair = [ycc(c) for c in pic[y ^ 1]]
                even = y % 2 == 0
                tx.tone(1500 if even else 2300, 4500)
                tx.tone(1900, 1500)
                tx.scan(half(2 if even else 1, [row, pair]), 44000)
            else:
                tx.tone(1500, 4500)
                tx.tone(1900, 1500)
                tx.scan(half(2, [row]), 69000)
                tx.tone(2300, 4500)
                tx.tone(1500, 1500)
                tx.scan(half(1, [row]), 69000)
    elif mode.startswith("martin"):
        ch = MARTIN_CH[mode]
        for y in range(lines):
            tx.tone(1200, 4862)
            tx.tone(1500, 572)
            for k in (1, 2, 0):
                tx.scan([c[k] for c in pic[y]], ch)
                tx.tone(1500, 572)
    elif mode.startswith("scottie"):
        ch = SCOTTIE_CH[mode]
        tx.tone(1200, 9000)
        for y in range(lines):
            tx.tone(1500, 1500)
            tx.scan([c[1] for c in pic[y]], ch)
            tx.tone(1500, 1500)
            tx.scan([c[2] for c in pic[y]], ch)
            tx.tone(1200, 9000)
            tx.tone(1500, 1500)
            tx.scan([c[0] for c in pic[y]], ch)
    else:
        ch = PD_CH[mode]
        for p in range(lines // 2):
            a = [ycc(c) for c in pic[2 * p]]
            b = [ycc(c) for c in pic[2 * p + 1]]
            tx.tone(1200, 20000)
            tx.tone(1500, 2080)
            tx.scan([c[0] for c in a], ch)
            tx.scan([(a[x][2] + b[x][2]) / 2 for x in range(w)], ch)
            tx.scan([(a[x][1] + b[x][1]) / 2 for x in range(w)], ch)
            tx.scan([c[0] for c in b], ch)
    tx.tone(0, 300000)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("out")
    ap.add_argument("--image")
    ap.add_argument("--mode", default="martin1", choices=sorted(MODES))
    ap.add_argument("--rate", type=int, default=44100)
    a = ap.parse_args()
    _, w, lines = MODES[a.mode]
    pic = load(a.image, w, lines) if a.image else test_card(w, lines)
    tx = Tx(a.rate)
    tx.tone(0, 200000)
    send(tx, a.mode, pic)
    with wave.open(a.out, "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(a.rate)
        f.writeframes(bytes(tx.out))
    print("%s: %s, %.1f s at %d Hz" % (a.out, a.mode, tx.n / a.rate, a.rate))


if __name__ == "__main__":
    main()
