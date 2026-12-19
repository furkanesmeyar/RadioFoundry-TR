#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# Copyright (c) 2026 Furkan Esmeyar TA1XF
"""Read the radio's clock or set it from this computer's, over the debug link's CLOCK command (docs/spec/clock.md 4).

    tools/rfclock.py [get] [--port P]                  the radio's time, and how far it is from this computer's
    tools/rfclock.py set [--port P]                    set it to this computer's UTC (keep the computer's clock synced)
    tools/rfclock.py set 2026-12-09T14:30:00 [--port P]  set it to a UTC time
"""
import argparse
import datetime
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rfoundry_debug import CLOCK as CMD_CLOCK, DebugLink, DebugLinkError  # noqa: E402

OP_GET, OP_SET = 0, 1
SOURCES = ["not set", "real-time clock", "computer", "GPS", "set by hand"]


def get(link):
    _, r = link.request(CMD_CLOCK, bytes([OP_GET]))
    is_set, unix_s, src, rtc = struct.unpack_from("<BIBB", r)
    return bool(is_set), unix_s, src, bool(rtc)


def utc(unix_s):
    return datetime.datetime.fromtimestamp(unix_s, datetime.timezone.utc).strftime("%Y-%m-%d %H:%M:%S UTC")


def show(link):
    is_set, unix_s, src, rtc = get(link)
    now = time.time()
    keeper = "kept by the real-time clock" if rtc else "kept while the radio runs (no real-time clock)"
    if not is_set:
        print("clock not set (%s); set it with: tools/rfclock.py set" % keeper)
        return
    name = SOURCES[src] if src < len(SOURCES) else str(src)
    print("%s  (from: %s; %s)" % (utc(unix_s), name, keeper))
    print("this computer: %s, the radio is %+.0f s off" % (utc(int(now)), unix_s - now))


def set_time(link, when):
    if when is None:
        # Send at the turn of a second, so the whole second sent is right to within the link's latency
        time.sleep(1.0 - time.time() % 1.0)
        unix_s = int(round(time.time()))
    else:
        t = datetime.datetime.fromisoformat(when)
        if t.tzinfo is None:
            t = t.replace(tzinfo=datetime.timezone.utc)
        unix_s = int(t.timestamp())
    link.request(CMD_CLOCK, struct.pack("<BI", OP_SET, unix_s), timeout=5.0)
    print("set to %s" % utc(unix_s))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("what", nargs="?", default="get", choices=["get", "set"])
    ap.add_argument("time", nargs="?", help="set: a UTC time, ISO 8601 (default: this computer's clock)")
    ap.add_argument("--port")
    a = ap.parse_args()
    try:
        with DebugLink(a.port) as link:
            if a.what == "set":
                set_time(link, a.time)
            show(link)
    except DebugLinkError as e:
        print("rfclock: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
