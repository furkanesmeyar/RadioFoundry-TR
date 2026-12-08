// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// Tools > Map's pack (docs/spec/map.md): the debug link's MAP command writing a pack built by tools/mapbuild.py from
// tests/data/map into a simulated NOR's map area (in order, the header last, a cut transfer or a bad CRC leaving no
// pack), then map_open, the levels, the tiles and their features as core/map reads them, and the projection.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "debuglink/debuglink.h"
#include "debuglink/debuglink_proto.h"
#include "map/map_pack.h"
#include "storage/storage.h"
#include "sim/sim_flash.h"

static int failures, checks;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

void storage_lock(void) { }
void storage_unlock(void) { }
void storage_quick_lock(void) { }
void storage_quick_unlock(void) { }

#define FLASH_SIZE	0x40000u
static const hal_flash_map_t map = {
	.settings_addr = 0x01000u, .settings_size = 0x02000u, .journal_addr = 0x03000u,
	.openfw_eeprom = 0, .openfw_flash = 0x08000u, .openfw_end = 0x10000u,
	.map_addr = 0x20000u, .map_size = 0x20000u,
};
const board_t board = { .name = "map-test", .flash = &sim_flash };

static uint8_t pack_data[0x20000];
static uint32_t pack_len;
static uint8_t out[256];

static size_t cmd(const uint8_t *req, uint16_t len)
{
	return debuglink_cmd_map(req, len, out, sizeof out);
}

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t v)
{
	for (int i = 0; i < 4; i++)
		p[i] = (uint8_t)(v >> (8 * i));
}

static bool read_area(uint32_t off, void *buf, uint32_t len)
{
	if (off > map.map_size || len > map.map_size - off)
		return false;
	memcpy(buf, sim_flash_data + map.map_addr + off, len);
	return true;
}

static bool begin(uint32_t size, uint32_t crc)
{
	uint8_t r[9] = { DL_MAP_OP_BEGIN };
	put32(r + 1, size);
	put32(r + 5, crc);
	return cmd(r, sizeof r) == 1u && out[0] == DL_ST_OK;
}

// Send [from, to) in 59-byte DATA requests; false when the radio refuses one or doesn't follow
static bool send(uint32_t from, uint32_t to)
{
	for (uint32_t off = from; off < to;) {
		uint8_t r[64] = { DL_MAP_OP_DATA };
		uint32_t n = to - off < 59u ? to - off : 59u;
		put32(r + 1, off);
		memcpy(r + 5, pack_data + off, n);
		if (cmd(r, (uint16_t)(5u + n)) != 5u || out[0] != DL_ST_OK || get32(out + 1) != off + n)
			return false;
		off += n;
	}
	return true;
}

static bool commit(void)
{
	uint8_t r = DL_MAP_OP_COMMIT;
	return cmd(&r, 1) == 1u && out[0] == DL_ST_OK;
}

static void test_load(void)
{
	uint8_t r = DL_MAP_OP_INFO;
	CHECK(cmd(&r, 1) == 35u && out[0] == DL_ST_OK && get32(out + 1) == map.map_size && get32(out + 5) == 0u);
	uint32_t crc = get32(pack_data + 12);
	CHECK(begin(pack_len, crc));
	CHECK(send(0, pack_len / 2));
	// A resent block: the radio says where it is instead of writing it twice
	uint8_t again[10] = { DL_MAP_OP_DATA };
	put32(again + 1, 0);
	CHECK(cmd(again, sizeof again) == 5u && out[0] == DL_ST_OK && get32(out + 1) == pack_len / 2);
	CHECK(send(pack_len / 2, pack_len));
	CHECK(commit());
	CHECK(memcmp(sim_flash_data + map.map_addr, pack_data, pack_len) == 0);
	CHECK(cmd(&r, 1) == 35u && get32(out + 5) == pack_len && get32(out + 9) == crc);
	CHECK(memcmp(out + 13, "Test \xD0\xDD", 7) == 0);		// the name in ISO 8859-9
	CHECK(sim_flash_violations() == 0u);
}

static void test_read(void)
{
	map_pack_t p;
	CHECK(map_open(&p, read_area, map.map_size));
	CHECK(p.levels == 2 && p.level[0].zoom == 8 && p.level[1].zoom == 11 && p.zoom == 9);
	CHECK((p.flags & MAP_FLAG_OSM) && (p.flags & MAP_FLAG_SEA));
	CHECK(p.box[0] == 320000000 && p.box[3] == 404000000);
	map_pack_t small;
	CHECK(!map_open(&small, read_area, MAP_HEADER + 10u));	// an area smaller than the pack holds no pack

	// The projection: Ankara's tile at zoom 11 (OpenStreetMap's tile 1210, 775), and the scale there (about 469 m a
	// pixel at zoom 8: 156543 cos(39.93) / 256)
	uint32_t x, y;
	map_world(328500000, 399300000, &x, &y);
	CHECK(x >> 21 == 1210u && y >> 21 == 775u);
	float mpp = map_metres_per_unit(y) * (float)(1u << 16);
	CHECK(mpp > 466.0f && mpp < 472.0f);
	CHECK(map_level_for(&p, 10, x, y) == 0 && map_level_for(&p, 12, x, y) == 1 && map_level_for(&p, 5, x, y) == 0);
	CHECK(map_level_for(&p, 15, 0, 0) == 0);		// outside every level: the least detailed

	// Every tile of both levels: the kinds come out of the groups they belong to, and the label is the city's
	int kinds[64] = { 0 };
	bool city = false;
	for (int l = 0; l < p.levels; l++) {
		const map_level_t *lv = &p.level[l];
		for (uint32_t ty = lv->ty0; ty < (uint32_t)lv->ty0 + lv->th; ty++) {
			for (uint32_t tx = lv->tx0; tx < (uint32_t)lv->tx0 + lv->tw; tx++) {
				uint32_t off, len;
				if (!map_tile(&p, read_area, l, tx, ty, &off, &len))
					continue;
				for (uint8_t g = 0; g < MAP_GROUPS; g++) {
					uint32_t a, e;
					CHECK(map_group(read_area, off, len, g, &a, &e));
					map_reader_t rd;
					map_reader_init(&rd, read_area, a, e);
					while (map_reader_more(&rd)) {
						uint8_t k = map_u8(&rd);
						CHECK(k / 16u == g && k < 64u);
						kinds[k & 63u]++;
						if (g == MAP_G_AREAS) {
							uint8_t rings = map_u8(&rd);
							for (uint8_t i = 0; i < rings; i++) {
								uint32_t n = map_varint(&rd);
								CHECK(n >= 3u && n <= 160u);
								for (uint32_t j = 0; j < 2u * n; j++)
									map_svarint(&rd);
							}
						} else if (g == MAP_G_LABELS) {
							map_s16(&rd);
							map_s16(&rd);
							map_u8(&rd);
							uint8_t n = map_u8(&rd);
							char name[32] = { 0 };
							map_bytes(&rd, name, n < 31 ? n : 31);
							city |= strncmp(name, "\xC7" "ankaya \xDE" "ehir", 14) == 0;
						} else {
							uint32_t n = map_varint(&rd);
							CHECK(n >= 2u);
							for (uint32_t j = 0; j < 2u * n; j++)
								map_svarint(&rd);
						}
						CHECK(!rd.bad);
					}
				}
			}
		}
	}
	CHECK(kinds[MAP_K_LAND] > 0 && kinds[MAP_K_MOTORWAY] > 0 && kinds[MAP_K_SECONDARY] > 0 && kinds[MAP_K_CITY] == 2);
	CHECK(city);
	uint32_t off, len;
	CHECK(!map_tile(&p, read_area, 0, p.level[0].tx0 + p.level[0].tw, p.level[0].ty0, &off, &len));
	CHECK(!map_tile(&p, read_area, 2, p.level[0].tx0, p.level[0].ty0, &off, &len));
}

static void test_refusals(void)
{
	map_pack_t p;
	uint32_t crc = get32(pack_data + 12);
	// A transfer cut halfway: BEGIN erased the header, so no pack is left
	CHECK(begin(pack_len, crc));
	CHECK(send(0, pack_len / 3));
	CHECK(!map_open(&p, read_area, map.map_size));
	CHECK(!commit());					// not all of it came
	// A pack whose bytes don't match BEGIN's CRC is refused at COMMIT
	CHECK(begin(pack_len, crc ^ 1u));
	CHECK(send(0, pack_len));
	CHECK(!commit() && !map_open(&p, read_area, map.map_size));
	// Too big for the area, or no transfer open
	CHECK(!begin(map.map_size + 1u, crc));
	uint8_t d[8] = { DL_MAP_OP_DATA };
	CHECK(cmd(d, sizeof d) == 1u && out[0] == DL_ST_REFUSED);
	// A good one again, then ERASE
	CHECK(begin(pack_len, crc) && send(0, pack_len) && commit() && map_open(&p, read_area, map.map_size));
	uint8_t e = DL_MAP_OP_ERASE;
	CHECK(cmd(&e, 1) == 1u && out[0] == DL_ST_OK && !map_open(&p, read_area, map.map_size));
	CHECK(sim_flash_violations() == 0u);
}

int main(int argc, char **argv)
{
	FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
	if (f == NULL) {
		printf("usage: mapTest PACK (make builds it from tests/data/map)\n");
		return 1;
	}
	pack_len = (uint32_t)fread(pack_data, 1, sizeof pack_data, f);
	fclose(f);
	sim_flash_create(FLASH_SIZE, &map);
	CHECK(storage_init());
	test_load();
	test_read();
	test_refusals();
	sim_flash_free();
	printf("mapTest: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
