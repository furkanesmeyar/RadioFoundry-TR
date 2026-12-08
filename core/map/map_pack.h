// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The map pack (docs/spec/map.md): a region's map, tiled by zoom level, built on a PC by tools/mapbuild.py and kept
// in the board's map area of the data flash. This file reads its header and finds its tiles; core/ui/map_draw.c draws
// them. No RTOS, no flash access of its own: every read goes through the caller's map_read_fn, so the host tests run
// it on a file.
#ifndef MAP_PACK_H
#define MAP_PACK_H

#include <stdint.h>
#include <stdbool.h>

#define MAP_MAGIC		0x504D4652u	// "RFMP"
#define MAP_VERSION		1u
#define MAP_HEADER		64u
#define MAP_LEVELS_MAX		8u
#define MAP_EXTENT_SHIFT	12		// a tile is 4096 units wide (MAP_EXTENT)
#define MAP_EXTENT		(1 << MAP_EXTENT_SHIFT)
#define MAP_ZOOM_MAX		20		// a level's zoom: a tile unit must be a whole number of world units
#define MAP_NAME_LEN		22u
#define MAP_FLAG_OSM		0x01u		// the data is OpenStreetMap's: the screen names it (ODbL)
#define MAP_FLAG_SEA		0x02u		// the pack draws the land: what it leaves is sea (else land)

// Kinds (tools/mapbuild.py KINDS): the group is kind / 16 (0 areas, 1 lines, 2 roads, 3 labels)
enum {
	MAP_K_LAND = 1, MAP_K_WATER = 2, MAP_K_GREEN = 3, MAP_K_FOREST = 4,
	MAP_K_RIVER = 16, MAP_K_BORDER_PROVINCE = 17, MAP_K_BORDER_COUNTRY = 18,
	MAP_K_STREET = 32, MAP_K_TERTIARY = 33, MAP_K_SECONDARY = 34, MAP_K_PRIMARY = 35, MAP_K_TRUNK = 36,
	MAP_K_MOTORWAY = 37,
	MAP_K_SUBURB = 48, MAP_K_TOWN = 49, MAP_K_CITY = 50,
};
enum { MAP_G_AREAS, MAP_G_LINES, MAP_G_ROADS, MAP_G_LABELS, MAP_GROUPS };

// Reads len bytes at offset off of the map area; false when the flash fails
typedef bool (*map_read_fn)(uint32_t off, void *buf, uint32_t len);

typedef struct {
	uint8_t zoom;
	uint16_t tx0, ty0, tw, th;	// the tiles it has, at its zoom
	uint32_t index;			// tw * th + 1 offsets: tile i's data is index[i] .. index[i + 1]
} map_level_t;

typedef struct {
	uint32_t size;			// bytes, header included
	uint32_t crc;			// CRC-32 of the bytes after the header
	uint8_t levels;			// in rising zoom
	uint8_t flags;			// MAP_FLAG_*
	uint8_t zoom;			// the zoom the screen opens at without a position
	int32_t box[4];			// lon min, lat min, lon max, lat max, degrees x 1e7
	int32_t lon_e7, lat_e7;		// where the screen opens without a position
	char name[MAP_NAME_LEN + 1];	// ISO 8859-9, as the fonts draw it
	map_level_t level[MAP_LEVELS_MAX];
} map_pack_t;

// The header and level table at the start of an area of area_size bytes: false when there is no pack, or one this
// firmware can't read (another version, a level outside the area). The tiles are checked as they are read
bool map_open(map_pack_t *p, map_read_fn read, uint32_t area_size);

// World coordinates: Web Mercator, the whole world 2^32 units wide and tall, x east and y south from 180 W, 85.05 N
void map_world(int32_t lon_e7, int32_t lat_e7, uint32_t *x, uint32_t *y);
// The other way: a world point in degrees x 1e7 (latitude by bisection on map_world, so the two agree to a unit)
void map_lonlat(uint32_t x, uint32_t y, int32_t *lon_e7, int32_t *lat_e7);
// Metres a world unit spans at y (the scale bar)
float map_metres_per_unit(uint32_t y);

// The level to draw at zoom z around world point x, y: the most detailed one at or below z that has a tile there,
// else the least detailed one. -1 without levels
int map_level_for(const map_pack_t *p, uint8_t z, uint32_t x, uint32_t y);
// The byte range of a tile of level l (offsets in the area); false when the tile is outside the level or empty
bool map_tile(const map_pack_t *p, map_read_fn read, int l, uint32_t tx, uint32_t ty, uint32_t *off, uint32_t *len);

// A tile's groups are read through this: a small window over the flash, refilled as the parser walks on
typedef struct {
	map_read_fn read;
	uint32_t pos, end;		// the next byte and the end of the range, area offsets
	uint8_t buf[128];
	uint32_t buf_at;		// area offset of buf[0]
	uint16_t buf_n;			// bytes valid in buf
	bool bad;			// a read failed or ran past the end: the rest of the range is skipped
} map_reader_t;

void map_reader_init(map_reader_t *r, map_read_fn read, uint32_t off, uint32_t end);
bool map_reader_more(const map_reader_t *r);
uint8_t map_u8(map_reader_t *r);
int16_t map_s16(map_reader_t *r);
uint32_t map_varint(map_reader_t *r);
int32_t map_svarint(map_reader_t *r);		// zigzag
void map_bytes(map_reader_t *r, void *out, uint32_t n);
// Group g's byte range of the tile at off (len bytes): false when the tile's group table is broken
bool map_group(map_read_fn read, uint32_t off, uint32_t len, uint8_t g, uint32_t *start, uint32_t *end);

#endif
