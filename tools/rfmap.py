#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# Copyright (c) 2026 Furkan Esmeyar TA1XF
"""Load a map pack (tools/mapbuild.py) into the radio for Tools > Map, over the debug link's MAP command
(docs/spec/map.md 6).

    tools/rfmap.py info [--port P]             the pack the radio holds
    tools/rfmap.py load PACK.rfmap [--port P]  write a pack (the old one is gone as soon as it starts)
    tools/rfmap.py erase [--port P]            remove the pack
"""
import argparse
import os
import struct
import sys
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rfoundry_debug import MAP as CMD_MAP, DebugLink, DebugLinkError  # noqa: E402

OP_INFO, OP_BEGIN, OP_DATA, OP_COMMIT, OP_ERASE = range(5)
HEADER = 64
CHUNK = 59		# the debug link's 64-byte request: op u8, offset u32, then the data


def info(link):
    _, r = link.request(CMD_MAP, bytes([OP_INFO]))
    area, size, crc = struct.unpack_from("<III", r)
    name = r[12:34].rstrip(b"\0").decode("iso-8859-9", "replace")
    return area, size, crc, name


def load(link, data):
    if data[:4] != b"RFMP":
        raise SystemExit("not a map pack (tools/mapbuild.py writes them)")
    size, crc = struct.unpack_from("<II", data, 8)
    if size != len(data) or zlib.crc32(data[HEADER:]) & 0xFFFFFFFF != crc:
        raise SystemExit("the pack is damaged: build it again")
    area = info(link)[0]
    if size > area:
        raise SystemExit("the pack is %d bytes, the radio's map area %d: build it with fewer levels or a smaller area"
                         % (size, area))
    link.request(CMD_MAP, struct.pack("<BII", OP_BEGIN, size, crc), timeout=5.0)
    off, t0, shown = 0, time.monotonic(), -1
    while off < size:
        chunk = data[off:off + CHUNK]
        # an erase of the next sector rides on the first write into it: give it time
        _, r = link.request(CMD_MAP, struct.pack("<BI", OP_DATA, off) + chunk, timeout=3.0)
        (off,) = struct.unpack_from("<I", r)
        pct = off * 100 // size
        if pct != shown:
            shown = pct
            print("\r%3d%%  %d / %d bytes" % (pct, off, size), end="", flush=True)
    print()
    link.request(CMD_MAP, bytes([OP_COMMIT]), timeout=10.0)
    print("loaded in %.0f s" % (time.monotonic() - t0))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("what", choices=["info", "load", "erase"])
    ap.add_argument("pack", nargs="?")
    ap.add_argument("--port")
    a = ap.parse_args()
    try:
        with DebugLink(a.port) as link:
            if a.what == "info":
                area, size, crc, name = info(link)
                print("map area %d bytes; %s" % (area, "pack %r, %d bytes, CRC %08X" % (name, size, crc) if size
                                                 else "no pack"))
            elif a.what == "load":
                if not a.pack:
                    ap.error("load needs a pack file")
                with open(a.pack, "rb") as f:
                    load(link, f.read())
            else:
                link.request(CMD_MAP, bytes([OP_ERASE]), timeout=5.0)
                print("pack removed")
    except DebugLinkError as e:
        print("rfmap: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
