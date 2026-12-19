#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# Copyright (c) 2026 Furkan Esmeyar TA1XF
"""Save Tools > SSTV's picture from the radio as a PNG, over the debug link's SSTV command (docs/spec/sstv.md 7).

    tools/rfsstv.py [info] [--port P]               the picture's state and mode
    tools/rfsstv.py save OUT.png [--scale N]        the picture the radio keeps now
    tools/rfsstv.py watch DIR [--scale N]           each picture as it ends, until Ctrl-C: the radio keeps only the
                                                    last one, so this keeps every picture of a pass

The picture is the radio's 160 x 120 at full color, before the screen's palette and dithering.
"""
import argparse
import datetime
import os
import struct
import sys
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rfoundry_debug import SSTV as CMD_SSTV, DebugLink, DebugLinkError  # noqa: E402

OP_INFO, OP_READ = 0, 1
STATES = ["idle", "receiving", "done"]
# core/sstv/sstv.h sstv_mode_t, in order
MODES = ["Robot 36", "Robot 72", "Martin M1", "Martin M2", "Scottie S1", "Scottie S2", "Scottie DX", "PD 50", "PD 90",
         "PD 120", "PD 180"]


def info(link):
    _, r = link.request(CMD_SSTV, bytes([OP_INFO]))
    state, mode, rows, serial, w, h, listening, vis_bad = struct.unpack_from("<BBHIHHBI", r)
    return {"state": state, "mode": mode, "rows": rows, "serial": serial, "w": w, "h": h,
            "listening": bool(listening), "vis_bad": vis_bad}


def mode_name(i):
    return MODES[i] if i < len(MODES) else "none"


def read(link, w, h):
    """The picture's pixels as bytes (RGB, row by row), and its serial; None when a new picture started mid-read"""
    total = w * h
    px = bytearray()
    serial = None
    while len(px) < total * 3:
        first = len(px) // 3
        _, r = link.request(CMD_SSTV, struct.pack("<BIH", OP_READ, first, 1000))
        s = struct.unpack_from("<I", r)[0]
        if serial is None:
            serial = s
        elif s != serial:
            return None, None
        px += r[4:]
    return bytes(px[:total * 3]), serial


def png(path, w, h, rgb, scale):
    raw = bytearray()
    for y in range(h * scale):
        row = rgb[(y // scale) * w * 3:(y // scale + 1) * w * 3]
        raw.append(0)
        for x in range(w):
            raw += row[x * 3:x * 3 + 3] * scale
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", w * scale, h * scale, 8, 2, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(bytes(raw), 9)))
        f.write(chunk(b"IEND", b""))


def save(link, path, scale):
    for _ in range(3):
        i = info(link)
        if i["mode"] >= len(MODES):
            sys.exit("rfsstv: no picture on the radio yet")
        rgb, serial = read(link, i["w"], i["h"])
        if rgb is not None:
            png(path, i["w"], i["h"], rgb, scale)
            part = "" if i["state"] != 1 else ", %d of %d rows so far" % (i["rows"], i["h"])
            print("%s: %s%s" % (path, mode_name(i["mode"]), part))
            return
    sys.exit("rfsstv: the picture kept changing while it was read")


def watch(link, folder, scale):
    os.makedirs(folder, exist_ok=True)
    seen = info(link)["serial"]	# the picture already there is not a new one
    print("waiting for pictures (Ctrl-C to stop); keep Tools > SSTV open on the radio")
    last_state = None
    while True:
        i = info(link)
        if i["state"] != last_state or i["state"] == 1:
            msg = "receiving %s, %d%%" % (mode_name(i["mode"]), i["rows"] * 100 // i["h"]) if i["state"] == 1 else \
                STATES[i["state"]] if i["state"] < len(STATES) else str(i["state"])
            print("\r%-40s" % msg, end="", flush=True)
            last_state = i["state"]
        if i["state"] == 2 and i["serial"] != seen:
            rgb, serial = read(link, i["w"], i["h"])
            if rgb is not None:
                stamp = datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%d_%H%M%S")
                name = os.path.join(folder, "sstv_%s_%s.png" % (stamp, mode_name(i["mode"]).replace(" ", "")))
                png(name, i["w"], i["h"], rgb, scale)
                print("\rsaved %s" % name + " " * 10)
                seen = serial
        time.sleep(2)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("op", nargs="?", default="info", choices=["info", "save", "watch"])
    ap.add_argument("path", nargs="?")
    ap.add_argument("--port")
    ap.add_argument("--scale", type=int, default=1, help="enlarge the PNG N times (pixels kept sharp)")
    a = ap.parse_args()
    if a.op in ("save", "watch") and not a.path:
        ap.error("%s needs a %s" % (a.op, "file" if a.op == "save" else "folder"))
    try:
        with DebugLink(a.port) as link:
            if a.op == "info":
                i = info(link)
                state = STATES[i["state"]] if i["state"] < len(STATES) else str(i["state"])
                print("picture: %s, %s, %d of %d rows, #%d; screen %s; refused VIS codes %d" % (
                    mode_name(i["mode"]), state, i["rows"], i["h"], i["serial"],
                    "open" if i["listening"] else "closed", i["vis_bad"]))
            elif a.op == "save":
                save(link, a.path, max(1, a.scale))
            else:
                watch(link, a.path, max(1, a.scale))
    except KeyboardInterrupt:
        print()
    except DebugLinkError as e:
        sys.exit("rfsstv: %s" % e)


if __name__ == "__main__":
    main()
