// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The map pack's header, levels and tiles (map_pack.h, docs/spec/map.md 3)
#include "map_pack.h"
#include <string.h>


static uint32_t le32(const uint8_t *b)
{
	return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static uint16_t le16(const uint8_t *b)
{
	return (uint16_t)(b[0] | b[1] << 8);
}

bool map_open(map_pack_t *p, map_read_fn read, uint32_t area_size)
{
	uint8_t h[MAP_HEADER];
	memset(p, 0, sizeof *p);
	if (read == NULL || area_size < MAP_HEADER || !read(0, h, sizeof h))
		return false;
	if (le32(h) != MAP_MAGIC || h[4] != MAP_VERSION || le16(h + 6) != MAP_HEADER)
		return false;
	uint8_t n = h[5];
	uint32_t size = le32(h + 8);
	if (n == 0 || n > MAP_LEVELS_MAX || size > area_size || size < MAP_HEADER + 16u * n)
		return false;
	p->size = size;
	p->crc = le32(h + 12);
	p->levels = n;
	for (int i = 0; i < 4; i++)
		p->box[i] = (int32_t)le32(h + 16 + 4 * i);
	memcpy(p->name, h + 32, MAP_NAME_LEN);
	p->name[MAP_NAME_LEN] = '\0';
	p->flags = h[54];
	p->zoom = h[55];
	p->lon_e7 = (int32_t)le32(h + 56);
	p->lat_e7 = (int32_t)le32(h + 60);
	uint8_t prev = 0;
	for (uint8_t i = 0; i < n; i++) {
		uint8_t e[16];
		if (!read(MAP_HEADER + 16u * i, e, sizeof e))
			return false;
		map_level_t *l = &p->level[i];
		l->zoom = e[0];
		l->tx0 = le16(e + 2);
		l->ty0 = le16(e + 4);
		l->tw = le16(e + 6);
		l->th = le16(e + 8);
		l->index = le32(e + 10);
		uint32_t tiles = (uint32_t)l->tw * l->th;
		// Rising zoom, a tile range inside the world, the index inside the pack
		if (l->zoom > MAP_ZOOM_MAX || (i && l->zoom <= prev) || tiles == 0 ||
		    (uint32_t)l->tx0 + l->tw > (1u << l->zoom) || (uint32_t)l->ty0 + l->th > (1u << l->zoom) ||
		    l->index < MAP_HEADER || l->index > size || (size - l->index) / 4u < tiles + 1u)
			return false;
		prev = l->zoom;
	}
	return true;
}

// No double and no libm in firmware (docs/spec/gotchas.md 13.12): the projection in single precision, with its own
// sin and log. Float keeps a position to about 2 m, a pixel at zoom 16: the tiles themselves are integers from the PC

// sin x for |x| <= 1.49 (85.05 degrees, Mercator's limit): its series to x^11, within 1e-7
static float sin_small(float x)
{
	float x2 = x * x;
	return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f * (1.0f - x2 / 110.0f)))));
}

// ln x for x > 0: the exponent from the float's bits, then atanh's series on the mantissa (within 1e-7)
static float log_small(float x)
{
	union { float f; uint32_t u; } v = { x };
	int e = (int)((v.u >> 23) & 0xFFu) - 127;
	v.u = (v.u & 0x007FFFFFu) | 0x3F800000u;	// the mantissa, 1 <= m < 2
	float t = (v.f - 1.0f) / (v.f + 1.0f), t2 = t * t;	// t <= 1/3
	float s = t * (1.0f + t2 * (1.0f / 3.0f + t2 * (1.0f / 5.0f + t2 * (1.0f / 7.0f + t2 * (1.0f / 9.0f)))));
	return 2.0f * s + (float)e * 0.69314718f;
}

void map_world(int32_t lon_e7, int32_t lat_e7, uint32_t *x, uint32_t *y)
{
	// x: 360 degrees across 2^32, as a multiply (2^64 / 3.6e9), no 64-bit division
	int64_t u = (int64_t)lon_e7 + 1800000000;
	u = u < 0 ? 0 : u > 3599999999 ? 3599999999 : u;
	*x = (uint32_t)(((uint64_t)u * 5124095576u) >> 32);
	int32_t lat = lat_e7 > 850511000 ? 850511000 : lat_e7 < -850511000 ? -850511000 : lat_e7;
	float s = sin_small((float)lat * (3.14159265f / 1.8e9f));
	float fy = 0.5f - log_small((1.0f + s) / (1.0f - s)) * (1.0f / (4.0f * 3.14159265f));
	fy = fy < 0.0f ? 0.0f : fy;
	*y = fy >= 1.0f ? 0xFFFFFFFFu : (uint32_t)(fy * 4294967296.0f);
}

void map_lonlat(uint32_t x, uint32_t y, int32_t *lon_e7, int32_t *lat_e7)
{
	// x * 3.6e9 / 2^32, a multiply and a shift
	*lon_e7 = (int32_t)(((uint64_t)x * 3600000000u) >> 32) - 1800000000;
	// y falls as the latitude rises: halve the range until it is one 1e-7 degree wide
	int32_t lo = -850511000, hi = 850511000;
	while (hi - lo > 1) {
		int32_t mid = lo + (hi - lo) / 2;
		uint32_t mx, my;
		map_world(0, mid, &mx, &my);
		if (my > y)
			lo = mid;
		else
			hi = mid;
	}
	*lat_e7 = lo;
}

// e^x for |x| <= pi: a short series on x / 1024, squared ten times; a scale bar needs a few digits
static float exp_small(float x)
{
	float t = x / 1024.0f;
	float e = 1.0f + t * (1.0f + t * (0.5f + t * (1.0f / 6.0f)));
	for (int i = 0; i < 10; i++)
		e *= e;
	return e;
}

float map_metres_per_unit(uint32_t y)
{
	// cos(latitude) = 1 / cosh(n), n the Mercator ordinate of y
	float n = 3.14159265f * (1.0f - (float)y * (2.0f / 4294967296.0f));
	float c = 2.0f / (exp_small(n) + exp_small(-n));
	return 40075016.686f * c / 4294967296.0f;
}

static bool level_has(const map_level_t *l, uint32_t x, uint32_t y)
{
	uint32_t tx = x >> (32 - l->zoom), ty = y >> (32 - l->zoom);
	if (l->zoom == 0)
		tx = ty = 0;
	return tx >= l->tx0 && tx < (uint32_t)l->tx0 + l->tw && ty >= l->ty0 && ty < (uint32_t)l->ty0 + l->th;
}

int map_level_for(const map_pack_t *p, uint8_t z, uint32_t x, uint32_t y)
{
	if (p->levels == 0)
		return -1;
	for (int i = p->levels - 1; i >= 0; i--) {
		if (p->level[i].zoom <= z && level_has(&p->level[i], x, y))
			return i;
	}
	return 0;
}

bool map_tile(const map_pack_t *p, map_read_fn read, int l, uint32_t tx, uint32_t ty, uint32_t *off, uint32_t *len)
{
	if (l < 0 || l >= p->levels)
		return false;
	const map_level_t *lv = &p->level[l];
	if (tx < lv->tx0 || ty < lv->ty0 || tx >= (uint32_t)lv->tx0 + lv->tw || ty >= (uint32_t)lv->ty0 + lv->th)
		return false;
	uint32_t i = (ty - lv->ty0) * lv->tw + (tx - lv->tx0);
	uint8_t b[8];
	if (!read(lv->index + 4u * i, b, sizeof b))
		return false;
	uint32_t a = le32(b), e = le32(b + 4);
	if (e <= a || e > p->size || a < MAP_HEADER)
		return false;
	*off = a;
	*len = e - a;
	return true;
}

bool map_group(map_read_fn read, uint32_t off, uint32_t len, uint8_t g, uint32_t *start, uint32_t *end)
{
	uint8_t t[8];
	if (g >= MAP_GROUPS || len < sizeof t || !read(off, t, sizeof t))
		return false;
	uint32_t a = le16(t + 2u * g), e = g + 1u < MAP_GROUPS ? le16(t + 2u * (g + 1u)) : len;
	if (a < sizeof t || e < a || e > len)
		return false;
	*start = off + a;
	*end = off + e;
	return true;
}

void map_reader_init(map_reader_t *r, map_read_fn read, uint32_t off, uint32_t end)
{
	r->read = read;
	r->pos = off;
	r->end = end;
	r->buf_at = off;
	r->buf_n = 0;
	r->bad = false;
}

bool map_reader_more(const map_reader_t *r)
{
	return !r->bad && r->pos < r->end;
}

uint8_t map_u8(map_reader_t *r)
{
	if (r->bad || r->pos >= r->end) {
		r->bad = true;
		return 0;
	}
	if (r->pos < r->buf_at || r->pos >= r->buf_at + r->buf_n) {
		uint32_t n = r->end - r->pos;
		n = n > sizeof r->buf ? sizeof r->buf : n;
		if (!r->read(r->pos, r->buf, n)) {
			r->bad = true;
			return 0;
		}
		r->buf_at = r->pos;
		r->buf_n = (uint16_t)n;
	}
	return r->buf[r->pos++ - r->buf_at];
}

int16_t map_s16(map_reader_t *r)
{
	uint8_t a = map_u8(r);
	return (int16_t)(a | map_u8(r) << 8);
}

uint32_t map_varint(map_reader_t *r)
{
	uint32_t v = 0;
	for (int shift = 0; shift < 35; shift += 7) {
		uint8_t b = map_u8(r);
		v |= (uint32_t)(b & 0x7Fu) << shift;
		if (!(b & 0x80u))
			return v;
	}
	r->bad = true;
	return 0;
}

int32_t map_svarint(map_reader_t *r)
{
	uint32_t v = map_varint(r);
	return (int32_t)(v >> 1) ^ -(int32_t)(v & 1u);
}

void map_bytes(map_reader_t *r, void *out, uint32_t n)
{
	uint8_t *o = out;
	for (uint32_t i = 0; i < n; i++)
		o[i] = map_u8(r);
}
