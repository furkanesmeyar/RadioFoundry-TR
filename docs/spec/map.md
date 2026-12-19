<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioFoundry Authors -->
<!-- Copyright (c) 2026 Furkan Esmeyar TA1XF -->

# Map

Tools > Map draws a region's map around our position, in the colors of the OpenStreetMap standard style. The map is a
pack the owner builds on a PC from OpenStreetMap or Natural Earth data and loads into the board's map area of the data
flash.

- Switch: `CONFIG_MAP` (`docs/build-config.md`), off by default. Needs a board with a map area (`hal_flash_map_t.map_*`;
  a board without one shows "No map loaded" and the MAP command answers unavailable).
- Firmware: `core/map/map_pack.c` (the format, no RTOS, no flash access of its own), `core/ui/map_draw.c` (drawing),
  `core/ui/ui_map.c` (the screen), `core/debuglink/debuglink_map.c` (the MAP command), `ui_svc_map_*` in
  `core/ui/ui_svc_storage.c` (reads under the storage lock).
- Host: `tools/mapbuild.py` builds a pack from a recipe; `tools/rfmap.py` loads it over the debug link.
- Tests: `tests/host/mapTest.c` (the MAP command into a simulated NOR, the pack's levels, tiles and features, the
  projection), the map flows of `tests/host/uiFlowTest.c`. The test pack is built from `tests/data/map`.

## 1. Data

| Source | License | What it gives |
|---|---|---|
| OpenStreetMap, through an Overpass API query (`out geom;`) | ODbL: the pack sets `MAP_FLAG_OSM` and the screen shows "(c)OSM" | roads, water, parks, forests, place names: a city |
| Natural Earth (GeoJSON) | public domain | land, lakes, rivers, country and province borders, major roads, cities: a country |
| Any GeoJSON | the data's own | a layer of one kind |

A recipe (JSON) names the pack, its box, where it opens, and its levels of detail; each level lists layers: a source,
a filter, the kind it becomes. `tools/mapbuild.py` documents the fields.

## 2. Projection

Web Mercator, as the slippy map tiles: the world is 2^32 units wide and tall, x east from 180 W, y south from
85.05 N. At view zoom z a pixel is 2^(24 - z) units. A level of zoom zl has the slippy tiles of zoom zl; a tile is
4096 units of its own (`MAP_EXTENT`), so one tile unit is 2^(20 - zl) world units (zl at most 20).

## 3. The pack

Little endian. The header (64 bytes):

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | `RFMP` |
| 4 | 1 | Version: 1 |
| 5 | 1 | Levels, 1 to 8, in rising zoom |
| 6 | 2 | Header size: 64 |
| 8 | 4 | Size of the pack, header included |
| 12 | 4 | CRC-32 (IEEE) of the bytes after the header |
| 16 | 16 | Box: lon min, lat min, lon max, lat max, degrees x 1e7 |
| 32 | 22 | Name, ISO 8859-9, NUL padded |
| 54 | 1 | Flags: 1 OpenStreetMap data, 2 sea background (every level draws the land) |
| 55 | 1 | The zoom it opens at |
| 56 | 8 | Where it opens: lon, lat, degrees x 1e7 |

Then a level table, 16 bytes a level: zoom u8, 0 u8, first tile x u16, first tile y u16, tiles across u16, tiles down
u16, index offset u32, 0 u16. A level's index holds tiles across x down + 1 offsets (u32, from the pack's start), row by
row: tile i's data runs from offset i to offset i + 1, empty when they are equal.

A tile starts with 4 group offsets (u16, from the tile's start), then its groups: 0 areas, 1 lines (rivers, borders),
2 roads, 3 labels. Inside a group, features in drawing order (kind, then a label's rank). Each starts with its kind
(u8, `MAP_K_*`; the group is kind / 16):

| Group | After the kind |
|---|---|
| Areas | rings u8, then per ring: points (varint), the points as zigzag varint deltas from the previous one (the first from 0, 0). At most 160 points per piece, every ring together: the tool cuts a bigger area into quarters of its tile |
| Lines, roads | points (varint, at most 255), the points as for areas |
| Labels | x s16, y s16 (tile units), rank u8 (1 the largest place), name length u8, name (ISO 8859-9) |

Points are tile units and may reach 64 units past the tile, so strokes meet across tiles. Areas fill even-odd.

## 4. Drawing

The level drawn at zoom z is the most detailed one at or below z that has a tile under the view's middle, else the
least detailed one. The screen draws the background (sea or land, flag 2), then each group across every tile in view,
so nothing of one tile covers a higher group of the next: areas, lines, the roads' casings, the roads, the labels.

| Kind | Color | Width by zoom |
|---|---|---|
| Land, water, green (park, grass, forest) | `F2EFE9`, `AAD3DF`, `C0DFAE` | areas |
| River | `AAD3DF` | 1, 2 from 13 |
| Country, province border | `9E6EAA` | country 1, 2 from 6; province 1 dashed, from 6 |
| Motorway, trunk, primary, secondary | `E892A2`, `F9B29C`, `FCD6A4`, `F7FABF`, cased `9A9A9A` from 3 pixels | see `style()` in map_draw.c |
| Tertiary, street | white, cased; one gray pixel line below 3 pixels | tertiary from 11, streets from 13 |
| City, town, suburb | `2B2B2B` on a white halo, a dot for cities and towns | cities by rank, towns from 7, suburbs from 13 |

Labels: the 10 best ranked in view, each name once, none over another or over the bottom row (the scale bar and the
attribution). The screen adds our position (a blue dot in a white ring), the scale bar (1, 2, 5 x 10^n m up to a third
of the width) and "(c)OSM" for OpenStreetMap data. Twelve colors: with the UI's they fit a 16-color panel.

## 5. The screen

Tools > Map, the last tool (no number key). It opens on our position (the GPS fix, else the fixed position of
Settings > Location) at zoom 12, else where the pack opens.

| Key | Does |
|---|---|
| Up, 3, the knob right | Zoom in (to 18) |
| Down, 1, the knob left | Zoom out (to 3) |
| 2 4 6 8, Left, Right | Move a third of the screen |
| 5 | Back to our position, and the view follows it again (5.2; "No position" toast without one) |
| 0 | Where the pack opens |
| Long 5 | The middle of the screen becomes the fixed position (Settings > Location; `CONFIG_POSITION`): a radio without a GPS sets where it is from the map, and APRS and DMR send it from then on. A toast says so |
| Back | Leaves |

A small cross marks the middle of the screen (what a long 5 saves), left out while our dot is there.
`map_lonlat` turns the middle back into degrees by bisection on `map_world`, so the two agree to 1e-7 degree.

### 5.1 The APRS layer

With `CONFIG_APRS_RX`, the stations heard with a position are drawn over the map, each as a 9 x 9 icon in a white
outline, from its symbol's code (either table):

| Icon | Codes |
|---|---|
| Car | `>` `a` `j` `P` |
| Truck | `k` `u` `v` `f` `R` `U` |
| Motorcycle, bicycle | `<` `b` |
| Person | `[` |
| House | `-` `y` `,` |
| Tower (digipeater, repeater) | `#` `r` |
| iGate (a diamond) | `&` `I` |
| Weather | `_` `W` |
| Boat | `Y` `s` `C` |
| Aircraft | `^` `'` `X` |
| Balloon | `O` |
| A dot | anything else |

Red, gray when its position is older than 30 minutes, the call beside it where there is room: calls never overlap
each other or the map's names (`map_label_hit`); a call left out shows in the strip when the station is picked.

| Key | Does |
|---|---|
| # | Picks the next station: the nearest to where the walk started first, then farther out, wrapping. The screen goes to it, a ring marks it, a strip over the map's bottom gives the call, the range and bearing from us (`ui_svc_aprs_range`) and the position's age; the age goes first on a narrow screen |
| OK | With a station picked: its page (APRS > Heard's station screen) |
| 7 | Hides or shows the layer (a toast says which). `*` is the Quick menu everywhere, so it isn't used |
| Back | With a station picked: lets go of it; else leaves |

The station's page has "Show on map" as its second row when the station has a position: it opens the map on it,
picked, at zoom 13 (`ui_map_show`). No list is kept by the map: every draw reads the APRS engine's table, and the
picked station is kept by its call.

### 5.2 Following our position

The screen reads our position again at each draw (at least once a second), so the dot moves with a moving GPS fix.
While the view follows, it moves with the dot too: once the dot is more than 2 pixels from the middle, the middle
becomes the dot (a fix that wanders a little at rest doesn't redraw the map each second; the map is redrawn only when
the dot moves a whole pixel). The view follows from opening on our position and from 5; moving it (2 4 6 8, Left,
Right), 0, a long 5, picking a station with # or opening on a station stops it. Zooming keeps it.

## 6. The MAP command

Debug link command `0x70`. One transfer at a time.

| Op | Request | Reply after the status |
|---|---|---|
| 0 INFO | none | area size u32, pack size u32 (0: no valid pack), CRC u32, name[22] |
| 1 BEGIN | size u32, CRC u32 | none. Erases the header sector: from here the area holds no pack |
| 2 DATA | offset u32, up to 59 bytes | the next offset u32. In order only: another offset is answered with the next one, nothing written. The header bytes wait in RAM; a sector is erased when the data first reaches it |
| 3 COMMIT | none | none. Reads the data back, checks its CRC against BEGIN's and the header's, then writes the header. Refused (7) when they differ or data is missing |
| 4 ERASE | none | none. Erases the header sector |

A transfer cut before COMMIT, or one refused there, leaves no pack. `tools/rfmap.py load` writes a 550 KB pack in a few
tens of seconds.
