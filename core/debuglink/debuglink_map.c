// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The MAP command (docs/spec/map.md 6): Tools > Map's pack written into the map area of the data flash. BEGIN takes the
// pack's size and CRC and erases the header sector, so a pack cut halfway is no pack; DATA writes in order, erasing each
// sector as the data reaches it; COMMIT checks the CRC of what the flash holds and writes the header last. tools/rfmap.py
// drives it.
#include <string.h>
#include "config.h"
#include "debuglink/debuglink.h"
#include "debuglink/debuglink_proto.h"

#if CONFIG_MAP
#include "board.h"
#include "storage/storage.h"
#include "map/map_pack.h"

// One transfer at a time (the debug link runs one command at a time, on the hostlink task)
static struct {
	bool open;
	uint32_t size, crc, next;
	uint32_t erased;		// bytes of the area erased so far, from 0
	uint8_t header[MAP_HEADER];	// written at COMMIT: until then the area has no valid pack
} tx;

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

// The map area, checked against the chip: 0 size when the board has none
static bool area(uint32_t *addr, uint32_t *size)
{
	const hal_flash_map_t *m = storage_map();
	if (m == NULL || board.flash == NULL || board.flash->erase == NULL || board.flash->erase_size != STORAGE_SECTOR ||
	    m->map_size == 0u || (m->map_addr % STORAGE_SECTOR) != 0u || m->map_addr > board.flash->size ||
	    m->map_size > board.flash->size - m->map_addr || !storage_ready())
		return false;
	*addr = m->map_addr;
	*size = m->map_size;
	return true;
}

static bool erase_to(uint32_t addr, uint32_t end)
{
	bool ok = true;
	storage_lock();
	while (ok && tx.erased < end) {
		ok = board.flash->erase(addr + tx.erased);
		tx.erased += STORAGE_SECTOR;
	}
	storage_unlock();
	return ok;
}

static bool read_area(uint32_t off, void *buf, uint32_t len)
{
	uint32_t addr, size;
	if (!area(&addr, &size) || off > size || len > size - off)
		return false;
	storage_lock();
	bool ok = board.flash->read(addr + off, buf, len);
	storage_unlock();
	return ok;
}

static size_t reply(uint8_t *out, uint8_t st)
{
	out[0] = st;
	return 1u;
}

size_t debuglink_cmd_map(const uint8_t *req, uint16_t len, uint8_t *out, size_t cap)
{
	uint32_t addr, size;
	if (len < 1u || cap < 40u)
		return reply(out, DL_ST_BAD_ARG);
	if (!area(&addr, &size))
		return reply(out, DL_ST_UNAVAILABLE);
	switch (req[0]) {
	case DL_MAP_OP_INFO: {		// -> area u32, pack size u32 (0: none), CRC u32, name[22]
		map_pack_t p;
		bool ok = map_open(&p, read_area, size);
		out[0] = DL_ST_OK;
		put32(out + 1, size);
		put32(out + 5, ok ? p.size : 0u);
		put32(out + 9, ok ? p.crc : 0u);
		memset(out + 13, 0, MAP_NAME_LEN);
		if (ok)
			memcpy(out + 13, p.name, MAP_NAME_LEN);
		return 13u + MAP_NAME_LEN;
	}
	case DL_MAP_OP_BEGIN:		// size u32, CRC-32 u32 (of the bytes after the header) -> none
		if (len != 9u)
			return reply(out, DL_ST_BAD_ARG);
		tx.size = get32(req + 1);
		tx.crc = get32(req + 5);
		if (tx.size <= MAP_HEADER || tx.size > size)
			return reply(out, DL_ST_BAD_ARG);
		tx.next = 0;
		tx.erased = 0;
		memset(tx.header, 0xFF, sizeof tx.header);
		tx.open = erase_to(addr, STORAGE_SECTOR);	// the old pack is gone from here on
		return reply(out, tx.open ? DL_ST_OK : DL_ST_REFUSED);
	case DL_MAP_OP_DATA: {		// offset u32, bytes -> next offset u32
		if (len < 6u || !tx.open)
			return reply(out, tx.open ? DL_ST_BAD_ARG : DL_ST_REFUSED);
		uint32_t off = get32(req + 1), n = len - 5u;
		if (off != tx.next) {	// a resent block, or one missed: say where to go on
			out[0] = DL_ST_OK;
			put32(out + 1, tx.next);
			return 5u;
		}
		if (n > tx.size - off)
			return reply(out, DL_ST_BAD_ARG);
		const uint8_t *d = req + 5;
		if (off < MAP_HEADER) {	// the header waits in RAM for COMMIT
			uint32_t h = MAP_HEADER - off < n ? MAP_HEADER - off : n;
			memcpy(tx.header + off, d, h);
			off += h;
			d += h;
			n -= h;
		}
		bool ok = true;
		if (n > 0u) {
			ok = erase_to(addr, off + n);
			if (ok) {
				storage_lock();
				ok = board.flash->write(addr + off, d, n);
				storage_unlock();
			}
		}
		if (!ok) {
			tx.open = false;
			return reply(out, DL_ST_REFUSED);
		}
		tx.next = off + n;
		out[0] = DL_ST_OK;
		put32(out + 1, tx.next);
		return 5u;
	}
	case DL_MAP_OP_COMMIT: {	// -> none; refused when the data's CRC isn't the one BEGIN gave
		if (!tx.open || tx.next != tx.size)
			return reply(out, DL_ST_REFUSED);
		uint8_t buf[64];
		uint32_t crc = 0;
		for (uint32_t o = MAP_HEADER; o < tx.size; o += sizeof buf) {
			uint32_t n = tx.size - o < sizeof buf ? tx.size - o : sizeof buf;
			if (!read_area(o, buf, n))
				return reply(out, DL_ST_REFUSED);
			crc = storage_crc32(crc, buf, n);
		}
		tx.open = false;
		if (crc != tx.crc || get32(tx.header + 12) != crc)
			return reply(out, DL_ST_REFUSED);
		storage_lock();
		bool ok = board.flash->write(addr, tx.header, MAP_HEADER);
		storage_unlock();
		map_pack_t p;
		return reply(out, ok && map_open(&p, read_area, size) ? DL_ST_OK : DL_ST_REFUSED);
	}
	case DL_MAP_OP_ERASE:		// -> none: no pack any more
		tx.open = false;
		tx.erased = 0;
		return reply(out, erase_to(addr, STORAGE_SECTOR) ? DL_ST_OK : DL_ST_REFUSED);
	default:
		return reply(out, DL_ST_BAD_ARG);
	}
}
#else
size_t debuglink_cmd_map(const uint8_t *req, uint16_t len, uint8_t *out, size_t cap)
{
	(void)req;
	(void)len;
	(void)cap;
	out[0] = DL_ST_UNAVAILABLE;
	return 1u;
}
#endif
