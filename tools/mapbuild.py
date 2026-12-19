#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# Copyright (c) 2026 Furkan Esmeyar TA1XF
"""Build a map pack for Tools > Map (docs/spec/map.md) from OpenStreetMap or Natural Earth data.

    tools/mapbuild.py RECIPE.json OUT.rfmap      build the pack a recipe describes
    tools/mapbuild.py --info PACK.rfmap          print a pack's header, levels and size

A recipe names the pack, its area and its levels of detail; each level lists layers: a source file, what to take from
it and the map kind it becomes. Sources are GeoJSON (Natural Earth's, or any export) and Overpass JSON (`out geom;`,
the output of an Overpass API query: https://overpass-turbo.eu exports it). Paths are relative to the recipe.

    {
      "name": "Turkiye",
      "bbox": [25.0, 35.5, 45.5, 42.5],          lon min, lat min, lon max, lat max
      "center": [32.85, 39.93], "zoom": 6,        where the screen opens without a position
      "attribution": "osm",                       the screen shows (c) OSM: data under ODbL
      "levels": [
        { "zoom": 5, "tolerance": 1.5, "layers": [
            { "src": "ne/ne_10m_land.geojson", "kind": "land" },
            { "src": "ne/ne_10m_populated_places_simple.geojson", "kind": "city", "min_pop": 500000 } ] },
        { "zoom": 13, "bbox": [32.68, 39.85, 32.95, 40.0], "layers": [
            { "src": "osm/ankara.json", "kind": "osm" } ] }
      ]
    }

Kinds: land water green forest river border_country border_province motorway trunk primary secondary tertiary street
city town suburb; "osm", which sorts Overpass elements into those by their tags; and "osm_land", the land an Overpass
export's coastline ways (natural=coastline) bound inside the level's box (a box the coast doesn't cross is land). Layer filters: "min_pop" (places),
"max_scalerank" (Natural Earth), "highways" (a list of OSM highway values for "osm", default all the radio draws).
"""
import json
import math
import os
import struct
import sys
import unicodedata
import zlib

MAGIC = b"RFMP"
PACK_VERSION = 1
HEADER = 64
EXTENT = 4096		# tile units a tile is wide (docs/spec/map.md 3)
BUFFER = 64		# units a clipped shape may reach past the tile's edge, so strokes meet across tiles
MAX_POINTS = 160	# points of one area piece, every ring together: the radio's polygon buffer (core/map/map_draw.c)
MAX_LINE = 255		# points of one line piece

# Map kinds (core/map/map_pack.h), in drawing order inside their group
KINDS = {
    "land": 1, "water": 2, "green": 3, "forest": 4,
    "river": 16, "border_province": 17, "border_country": 18,
    "street": 32, "tertiary": 33, "secondary": 34, "primary": 35, "trunk": 36, "motorway": 37,
    "suburb": 48, "town": 49, "city": 50,
}
AREA, LINE, LABEL = 0, 1, 2
GROUP_OF = lambda k: 0 if k < 16 else 1 if k < 32 else 2 if k < 48 else 3
SHAPE_OF = lambda k: AREA if k < 16 else LINE if k < 48 else LABEL

OSM_HIGHWAY = {
    "motorway": "motorway", "motorway_link": "motorway", "trunk": "trunk", "trunk_link": "trunk",
    "primary": "primary", "primary_link": "primary", "secondary": "secondary", "secondary_link": "secondary",
    "tertiary": "tertiary", "tertiary_link": "tertiary", "residential": "street", "unclassified": "street",
    "living_street": "street",
}
OSM_PLACE = {"city": "city", "town": "town", "suburb": "suburb", "quarter": "suburb", "neighbourhood": "suburb",
             "village": "suburb"}
NE_ROAD = {"Major Highway": "motorway", "Secondary Highway": "primary", "Road": "secondary", "Track": None,
           "Beltway": "trunk", "Bypass": "trunk", "Ferry": None, "Ferry, seasonal": None, "Unknown": "secondary"}

# ISO 8859-9 (the radio's text, core/ui/font.h): Latin-1 with the six Turkish letters in place of Icelandic ones
LATIN5 = {"Ğ": 0xD0, "İ": 0xDD, "Ş": 0xDE, "ğ": 0xF0, "ı": 0xFD, "ş": 0xFE}


def radio_text(s, limit=31):
    """A name as the bytes the radio draws: ISO 8859-9, other letters without their accents"""
    out = bytearray()
    for ch in s or "":
        if ch in LATIN5:
            out.append(LATIN5[ch])
        elif 0x20 <= ord(ch) < 0x7F or (0xA0 <= ord(ch) <= 0xFF and ord(ch) not in (0xD0, 0xDD, 0xDE, 0xF0, 0xFD, 0xFE)):
            out.append(ord(ch))
        else:
            base = unicodedata.normalize("NFKD", ch).encode("ascii", "ignore")
            out += base[:1]
        if len(out) >= limit:
            break
    return bytes(out)


# --- projection: Web Mercator, as the slippy map tiles ---

def world_xy(lon, lat):
    """lon, lat in degrees to 0..1 world fractions, y down"""
    lat = max(min(lat, 85.0511), -85.0511)
    x = (lon + 180.0) / 360.0
    s = math.sin(math.radians(lat))
    y = 0.5 - math.log((1 + s) / (1 - s)) / (4 * math.pi)
    return x, y


# --- geometry: simplification and clipping on integer tile units ---

def simplify(pts, tol):
    """Douglas-Peucker on a list of (x, y); keeps the ends"""
    if len(pts) < 3 or tol <= 0:
        return pts
    keep = [False] * len(pts)
    keep[0] = keep[-1] = True
    stack = [(0, len(pts) - 1)]
    t2 = tol * tol
    while stack:
        a, b = stack.pop()
        ax, ay = pts[a]
        bx, by = pts[b]
        dx, dy = bx - ax, by - ay
        dd = dx * dx + dy * dy
        best, bi = -1.0, -1
        for i in range(a + 1, b):
            px, py = pts[i]
            if dd == 0:
                d = (px - ax) ** 2 + (py - ay) ** 2
            else:
                t = ((px - ax) * dx + (py - ay) * dy) / dd
                t = 0 if t < 0 else 1 if t > 1 else t
                d = (px - ax - t * dx) ** 2 + (py - ay - t * dy) ** 2
            if d > best:
                best, bi = d, i
        if best > t2:
            keep[bi] = True
            stack.append((a, bi))
            stack.append((bi, b))
    return [p for p, k in zip(pts, keep) if k]


def clip_ring(ring, x0, y0, x1, y1):
    """Sutherland-Hodgman against a rectangle: the ring (closed implicitly) inside it"""
    def edge(pts, inside, cross):
        out = []
        n = len(pts)
        for i in range(n):
            p, q = pts[i - 1], pts[i]
            pi, qi = inside(p), inside(q)
            if qi:
                if not pi:
                    out.append(cross(p, q))
                out.append(q)
            elif pi:
                out.append(cross(p, q))
        return out

    def at_x(xc):
        return lambda p, q: (xc, p[1] + (q[1] - p[1]) * (xc - p[0]) / (q[0] - p[0]))

    def at_y(yc):
        return lambda p, q: (p[0] + (q[0] - p[0]) * (yc - p[1]) / (q[1] - p[1]), yc)
    pts = ring
    for inside, cross in ((lambda p: p[0] >= x0, at_x(x0)), (lambda p: p[0] <= x1, at_x(x1)),
                          (lambda p: p[1] >= y0, at_y(y0)), (lambda p: p[1] <= y1, at_y(y1))):
        if not pts:
            break
        pts = edge(pts, inside, cross)
    return pts


def clip_line(line, x0, y0, x1, y1):
    """A polyline cut to a rectangle: the pieces inside (Liang-Barsky per segment, joined where they touch)"""
    pieces, cur = [], []
    for i in range(len(line) - 1):
        (ax, ay), (bx, by) = line[i], line[i + 1]
        dx, dy = bx - ax, by - ay
        t0, t1 = 0.0, 1.0
        ok = True
        for p, q in ((-dx, ax - x0), (dx, x1 - ax), (-dy, ay - y0), (dy, y1 - ay)):
            if p == 0:
                if q < 0:
                    ok = False
                    break
            else:
                t = q / p
                if p < 0:
                    t0 = max(t0, t)
                else:
                    t1 = min(t1, t)
        if not ok or t0 > t1:
            if cur:
                pieces.append(cur)
                cur = []
            continue
        a = (ax + t0 * dx, ay + t0 * dy)
        b = (ax + t1 * dx, ay + t1 * dy)
        if not cur:
            cur = [a]
        elif cur[-1] != a:
            pieces.append(cur)
            cur = [a]
        cur.append(b)
        if t1 < 1.0:
            pieces.append(cur)
            cur = []
    if cur:
        pieces.append(cur)
    return [p for p in pieces if len(p) >= 2]


def ring_area(r):
    a = 0.0
    for i in range(len(r)):
        x0, y0 = r[i - 1]
        x1, y1 = r[i]
        a += x0 * y1 - x1 * y0
    return abs(a) / 2


def dedupe(pts):
    out = []
    for p in pts:
        q = (int(round(p[0])), int(round(p[1])))
        if not out or out[-1] != q:
            out.append(q)
    return out


# --- sources ---

def load_json(path, cache={}):
    if path not in cache:
        with open(path, encoding="utf-8") as f:
            cache[path] = json.load(f)
    return cache[path]


def in_box(coords, box):
    lo0, la0, lo1, la1 = box
    return any(lo0 <= c[0] <= lo1 and la0 <= c[1] <= la1 for c in coords)


def box_hits(coords, box):
    """The shape's own box meets box"""
    xs = [c[0] for c in coords]
    ys = [c[1] for c in coords]
    return not (max(xs) < box[0] or min(xs) > box[2] or max(ys) < box[1] or min(ys) > box[3])


def coast_land(src, box):
    """The land inside box from OpenStreetMap's coastline ways (natural=coastline, land on their left): the ways joined
    end to end, closed ones (islands) kept as rings, open ones cut to the box and closed along its edge, walking it
    counterclockwise from where a piece leaves to where the next one enters. A box the coast never crosses is land."""
    ways = [[(p["lon"], p["lat"]) for p in e["geometry"] if p] for e in src["elements"]
            if e["type"] == "way" and (e.get("tags") or {}).get("natural") == "coastline" and e.get("geometry")]
    # Join: a way that starts where another ends goes on from it
    chains = []
    by_start = {}
    for w in ways:
        if len(w) >= 2:
            by_start.setdefault(w[0], []).append(w)
    used = set()
    for w in ways:
        if id(w) in used or len(w) < 2:
            continue
        # walk back to the start of this chain, then forward
        chain = list(w)
        used.add(id(w))
        grown = True
        while grown and chain[0] != chain[-1]:
            grown = False
            for nxt in by_start.get(chain[-1], []):
                if id(nxt) not in used:
                    used.add(id(nxt))
                    chain += nxt[1:]
                    grown = True
                    break
        chains.append(chain)
    # Chains that end where another starts after all (joined from its middle): join them too
    merged = True
    while merged:
        merged = False
        for a in chains:
            if a[0] == a[-1]:
                continue
            for b in chains:
                if b is not a and b[0] == a[-1] and b[0] != b[-1]:
                    a += b[1:]
                    chains.remove(b)
                    merged = True
                    break
            if merged:
                break
    lo0, la0, lo1, la1 = box
    W, H = lo1 - lo0, la1 - la0
    per = 2 * (W + H)
    eps = 1e-9

    def t_of(p):
        x, y = p
        if abs(y - la0) < eps:
            return x - lo0
        if abs(x - lo1) < eps:
            return W + (y - la0)
        if abs(y - la1) < eps:
            return W + H + (lo1 - x)
        if abs(x - lo0) < eps:
            return 2 * W + H + (la1 - y)
        return None

    corners = [(W, (lo1, la0)), (W + H, (lo1, la1)), (2 * W + H, (lo0, la1)), (per, (lo0, la0))]
    rings, pieces = [], []
    for c in chains:
        if c[0] == c[-1]:
            r = clip_ring(c[:-1], lo0, la0, lo1, la1)
            if len(r) >= 3:
                rings.append(r)
            continue
        for piece in clip_line(c, lo0, la0, lo1, la1):
            ta, tb = t_of(piece[0]), t_of(piece[-1])
            if ta is None or tb is None:
                print("mapbuild: a coastline ends inside the box (the data stops there): skipped", file=sys.stderr)
                continue
            pieces.append([piece, ta, tb])
    if not pieces and not rings:
        return [[(lo0, la0), (lo1, la0), (lo1, la1), (lo0, la1)]]
    left = list(range(len(pieces)))
    while left:
        start = left.pop(0)
        ring = list(pieces[start][0])
        t = pieces[start][2]
        cur = start
        while True:
            # the next entry counterclockwise from t: the start piece's own entry closes the ring
            cands = [(((pieces[i][1] - t) % per), i) for i in left + [start]]
            d, nxt = min(cands)
            # the corners passed on the way
            for ct, cp in sorted(corners, key=lambda c: (c[0] - t) % per):
                if 0 < (ct - t) % per < d:
                    ring.append(cp)
            if nxt == start:
                break
            left.remove(nxt)
            ring += pieces[nxt][0]
            t = pieces[nxt][2]
            cur = nxt
        rings.append(ring)
    return rings


def features(layer, base, box):
    """(kind, shape, [rings or line points as (lon, lat)], name, rank) from one layer"""
    src = load_json(os.path.join(base, layer["src"]))
    kind = layer["kind"]
    if kind == "osm_land":
        for ring in coast_land(src, box):
            yield "land", AREA, [ring], "", 0
        return
    if "elements" in src:
        yield from osm_features(src, layer, box)
        return
    for f in src.get("features", []):
        g = f.get("geometry")
        if not g:
            continue
        props = f.get("properties") or {}
        if "max_scalerank" in layer and props.get("scalerank", 0) > layer["max_scalerank"]:
            continue
        k = kind
        if kind == "ne_roads":
            k = NE_ROAD.get(props.get("type"), "secondary")
            if k is None or props.get("featurecla") == "Ferry":
                continue
        t = g["type"]
        if KINDS[k] >= 48:
            if t != "Point":
                continue
            pop = props.get("pop_max") or 0
            if pop < layer.get("min_pop", 0):
                continue
            lon, lat = g["coordinates"][:2]
            if not (box[0] <= lon <= box[2] and box[1] <= lat <= box[3]):
                continue
            yield k, LABEL, [[(lon, lat)]], props.get("name") or "", rank_of(pop)
            continue
        parts = []
        if t == "Polygon":
            parts = [g["coordinates"]]
        elif t == "MultiPolygon":
            parts = g["coordinates"]
        elif t == "LineString":
            parts = [[g["coordinates"]]]
        elif t == "MultiLineString":
            parts = [[l] for l in g["coordinates"]]
        for rings in parts:
            if not rings or not box_hits(rings[0], box):
                continue
            yield k, SHAPE_OF(KINDS[k]), [[tuple(c[:2]) for c in r] for r in rings], "", 0


def rank_of(pop):
    """A place's label rank, 1 (largest) .. 15, from its population"""
    if pop <= 0:
        return 15
    return max(1, min(15, int(16 - math.log10(pop) * 2)))


def osm_features(src, layer, box):
    allowed = set(layer.get("highways", OSM_HIGHWAY))
    for e in src["elements"]:
        tags = e.get("tags") or {}
        if e["type"] == "node":
            k = OSM_PLACE.get(tags.get("place"))
            if k and tags.get("name"):
                pop = int(tags.get("population", "0").replace(".", "").replace(",", "") or 0) if tags.get(
                    "population", "").replace(".", "").replace(",", "").isdigit() else 0
                rank = {"city": 3, "town": 6, "suburb": 9}[k] + (1 if tags.get("place") == "village" else 0)
                if pop:
                    rank = min(rank, rank_of(pop))
                if box[0] <= e["lon"] <= box[2] and box[1] <= e["lat"] <= box[3]:
                    yield k, LABEL, [[(e["lon"], e["lat"])]], tags.get("name:tr") or tags["name"], rank
            continue
        geom = e.get("geometry")
        if not geom or e["type"] != "way":
            continue
        pts = [(p["lon"], p["lat"]) for p in geom if p]
        if len(pts) < 2:
            continue
        closed = pts[0] == pts[-1] and len(pts) >= 4
        hw = tags.get("highway")
        if hw in OSM_HIGHWAY and hw in allowed and tags.get("area") != "yes":
            yield OSM_HIGHWAY[hw], LINE, [pts], tags.get("name", ""), 0
        elif tags.get("waterway") in ("river", "canal", "stream"):
            yield "river", LINE, [pts], "", 0
        elif closed and tags.get("natural") == "water":
            yield "water", AREA, [pts], "", 0
        elif closed and (tags.get("leisure") == "park" or tags.get("landuse") in ("grass", "recreation_ground",
                                                                                     "cemetery")):
            yield "green", AREA, [pts], "", 0
        elif closed and (tags.get("landuse") == "forest" or tags.get("natural") == "wood"):
            yield "forest", AREA, [pts], "", 0


# --- the pack ---

def zigzag(v):
    return (v << 1) ^ (v >> 31)


def varint(v, out):
    while v >= 0x80:
        out.append((v & 0x7F) | 0x80)
        v >>= 7
    out.append(v)


def encode_points(pts, out):
    varint(len(pts), out)
    px = py = 0
    for x, y in pts:
        varint(zigzag(x - px) & 0xFFFFFFFF, out)
        varint(zigzag(y - py) & 0xFFFFFFFF, out)
        px, py = x, y


def split_area(rings, x0, y0, x1, y1, depth=0):
    """Area pieces of at most MAX_POINTS points: a piece too big is cut into quarters of its rectangle"""
    clipped = [dedupe(clip_ring(r, x0 - BUFFER, y0 - BUFFER, x1 + BUFFER, y1 + BUFFER)) for r in rings]
    clipped = [r for r in clipped if len(r) >= 3 and ring_area(r) > 0]
    if not clipped:
        return []
    if sum(len(r) for r in clipped) <= MAX_POINTS:
        return [clipped]
    if depth >= 6:
        # Still too dense: drop the smallest rings first
        clipped.sort(key=ring_area, reverse=True)
        out, n = [], 0
        for r in clipped:
            if n + len(r) > MAX_POINTS:
                break
            out.append(r)
            n += len(r)
        return [out] if out else []
    mx, my = (x0 + x1) / 2, (y0 + y1) / 2
    out = []
    for a, b, c, d in ((x0, y0, mx, my), (mx, y0, x1, my), (x0, my, mx, y1), (mx, my, x1, y1)):
        out += split_area(clipped, a, b, c, d, depth + 1)
    return out


class Level:
    def __init__(self, zoom, box):
        self.zoom = zoom
        n = 1 << zoom
        x0, y1 = world_xy(box[0], box[1])
        x1, y0 = world_xy(box[2], box[3])
        self.tx0, self.ty0 = int(x0 * n), int(y0 * n)
        self.tx1, self.ty1 = int(x1 * n), int(y1 * n)
        self.tiles = {}		# (tx, ty) -> [[] for each group]

    def units(self, lon, lat):
        x, y = world_xy(lon, lat)
        s = (1 << self.zoom) * EXTENT
        return x * s, y * s

    def add(self, kind, shape, rings, name, rank, tol):
        k = KINDS[kind]
        if shape == LABEL:
            x, y = self.units(*rings[0][0])
            tx, ty = int(x // EXTENT), int(y // EXTENT)
            if self.tx0 <= tx <= self.tx1 and self.ty0 <= ty <= self.ty1:
                b = bytearray([k])
                b += struct.pack("<hhB", int(x - tx * EXTENT), int(y - ty * EXTENT), rank)
                t = radio_text(name)
                b += bytes([len(t)]) + t
                self.group(tx, ty, 3).append((rank, b))
            return
        proj = [[self.units(lon, lat) for lon, lat in r] for r in rings]
        proj = [simplify(r, tol) for r in proj]
        if shape == AREA:
            proj = [r[:-1] if len(r) > 1 and r[0] == r[-1] else r for r in proj]
            proj = [r for r in proj if len(r) >= 3 and ring_area(r) >= tol * tol * 2]
            if not proj:
                return
        xs = [p[0] for r in proj for p in r]
        ys = [p[1] for r in proj for p in r]
        for tx in range(max(self.tx0, int((min(xs) - BUFFER) // EXTENT)), min(self.tx1, int((max(xs) + BUFFER) // EXTENT)) + 1):
            for ty in range(max(self.ty0, int((min(ys) - BUFFER) // EXTENT)), min(self.ty1, int((max(ys) + BUFFER) // EXTENT)) + 1):
                ox, oy = tx * EXTENT, ty * EXTENT
                if shape == AREA:
                    local = [[(x - ox, y - oy) for x, y in r] for r in proj]
                    for piece in split_area(local, 0, 0, EXTENT, EXTENT):
                        b = bytearray([k, len(piece)])
                        for r in piece:
                            encode_points(r, b)
                        self.group(tx, ty, 0).append((k, b))
                else:
                    local = [(x - ox, y - oy) for x, y in proj[0]]
                    for piece in clip_line(local, -BUFFER, -BUFFER, EXTENT + BUFFER, EXTENT + BUFFER):
                        piece = dedupe(piece)
                        for i in range(0, len(piece) - 1, MAX_LINE - 1):
                            part = piece[i:i + MAX_LINE]
                            if len(part) >= 2:
                                b = bytearray([k])
                                encode_points(part, b)
                                self.group(tx, ty, GROUP_OF(k)).append((k, b))

    def group(self, tx, ty, g):
        return self.tiles.setdefault((tx, ty), [[], [], [], []])[g]

    def tile_bytes(self, tx, ty):
        groups = self.tiles.get((tx, ty))
        if not groups:
            return b""
        body = bytearray()
        offs = []
        for g, feats in enumerate(groups):
            offs.append(8 + len(body))
            # areas and lines by kind (drawing order), labels by rank (largest first)
            for _, b in sorted(feats, key=lambda f: f[0]):
                body += b
        return struct.pack("<4H", *offs) + bytes(body)


def build(recipe_path, out_path):
    with open(recipe_path, encoding="utf-8") as f:
        r = json.load(f)
    base = os.path.dirname(os.path.abspath(recipe_path))
    box = r["bbox"]
    levels = []
    for lv in sorted(r["levels"], key=lambda l: l["zoom"]):
        lbox = lv.get("bbox", box)
        L = Level(lv["zoom"], lbox)
        tol = lv.get("tolerance", 1.5) * EXTENT / 256		# pixels at the level's own zoom, in tile units
        n = 0
        for layer in lv["layers"]:
            for kind, shape, rings, name, rank in features(layer, base, lbox):
                L.add(kind, shape, rings, name, rank, tol)
                n += 1
        levels.append(L)
        print("level z%d: %d features, %d tiles" % (L.zoom, n, len(L.tiles)), file=sys.stderr)

    # Layout: header, level table, then each level's index (an offset per tile and one past the last) and its tiles
    table = bytearray()
    body = bytearray()
    pos = HEADER + 16 * len(levels)
    for L in levels:
        tw, th = L.tx1 - L.tx0 + 1, L.ty1 - L.ty0 + 1
        index_off = pos + len(body)
        data = bytearray()
        offs = []
        data_start = index_off + 4 * (tw * th + 1)
        for ty in range(L.ty0, L.ty1 + 1):
            for tx in range(L.tx0, L.tx1 + 1):
                offs.append(data_start + len(data))
                data += L.tile_bytes(tx, ty)
        offs.append(data_start + len(data))
        body += struct.pack("<%dI" % len(offs), *offs) + data
        table += struct.pack("<BBHHHHIH", L.zoom, 0, L.tx0, L.ty0, tw, th, index_off, 0)
    payload = bytes(table) + bytes(body)
    size = HEADER + len(payload)
    cx, cy = r.get("center", [(box[0] + box[2]) / 2, (box[1] + box[3]) / 2])
    flags = 1 if r.get("attribution") == "osm" else 0
    if all(any(layer["kind"] in ("land", "osm_land") for layer in lv["layers"]) for lv in r["levels"]):
        flags |= 2		# every level draws the land: the background is sea
    hdr = MAGIC + struct.pack("<BBHII", PACK_VERSION, len(levels), HEADER, size, zlib.crc32(payload) & 0xFFFFFFFF)
    hdr += struct.pack("<4i", *(int(round(v * 1e7)) for v in box))
    hdr += radio_text(r.get("name", ""), 21).ljust(22, b"\0")
    hdr += struct.pack("<BBii", flags, r.get("zoom", levels[0].zoom), int(round(cx * 1e7)), int(round(cy * 1e7)))
    hdr = hdr.ljust(HEADER, b"\0")
    assert len(hdr) == HEADER, len(hdr)
    with open(out_path, "wb") as f:
        f.write(hdr + payload)
    print("wrote %s: %d bytes" % (out_path, size), file=sys.stderr)
    return size


def info(path):
    with open(path, "rb") as f:
        d = f.read()
    if d[:4] != MAGIC:
        raise SystemExit("not a map pack")
    ver, nl, hs, size, crc = struct.unpack_from("<BBHII", d, 4)
    box = [v / 1e7 for v in struct.unpack_from("<4i", d, 16)]
    name = d[32:54].rstrip(b"\0").decode("iso-8859-9")
    flags, zoom, cx, cy = struct.unpack_from("<BBii", d, 54)
    ok = zlib.crc32(d[HEADER:size]) & 0xFFFFFFFF == crc
    print("%s: version %d, %d bytes, crc %s, name %r, bbox %s, opens at z%d (%.4f, %.4f)%s" % (
        path, ver, size, "ok" if ok else "BAD", name, box, zoom, cx / 1e7, cy / 1e7, ", (c) OSM" if flags & 1 else ""))
    for i in range(nl):
        z, _, tx0, ty0, tw, th, io, _ = struct.unpack_from("<BBHHHHIH", d, HEADER + 16 * i)
        offs = struct.unpack_from("<%dI" % (tw * th + 1), d, io)
        used = sum(1 for a, b in zip(offs, offs[1:]) if b > a)
        print("  z%-2d tiles %dx%d from %d,%d: %d with data, %d bytes" % (z, tw, th, tx0, ty0, used, offs[-1] - io))


def main():
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == "--info":
        info(a[1])
        return 0
    if len(a) == 2:
        build(a[0], a[1])
        return 0
    sys.stderr.write(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
