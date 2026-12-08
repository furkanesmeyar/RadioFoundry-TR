// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// Tools > Map's drawing (map_draw.h, docs/spec/map.md 4): the tiles around the view, group by group across them, so a
// road is never under a park of the next tile. Colors and widths follow the OpenStreetMap standard style, cut down to
// the dozen colors a 16-color panel has room for beside the UI's. Areas are filled scanline by scanline (even-odd, so
// a lake inside a forest stays a lake), lines are Bresenham runs of squares as wide as the road.
#include "config.h"
#if CONFIG_MAP
#include <string.h>
#include "map_draw.h"
#include "ui_screens.h"

// The style's colors (OpenStreetMap Carto: land, water, park, motorway ... secondary, casing)
#define C_LAND		RGB565(0xF2, 0xEF, 0xE9)
#define C_WATER		RGB565(0xAA, 0xD3, 0xDF)
#define C_GREEN		RGB565(0xC0, 0xDF, 0xAE)
#define C_BORDER	RGB565(0x9E, 0x6E, 0xAA)
#define C_MOTORWAY	RGB565(0xE8, 0x92, 0xA2)
#define C_TRUNK		RGB565(0xF9, 0xB2, 0x9C)
#define C_PRIMARY	RGB565(0xFC, 0xD6, 0xA4)
#define C_SECONDARY	RGB565(0xF7, 0xFA, 0xBF)
#define C_WHITE		RGB565(0xFF, 0xFF, 0xFF)
#define C_CASING	RGB565(0x9A, 0x9A, 0x9A)

// One area piece in tile units (pixels are worked out per edge: half the RAM of pixel coordinates, which need 32 bits
// at a high zoom): tools/mapbuild.py cuts areas to this many points (MAX_POINTS)
#define MAX_POINTS	160
#define MAX_RINGS	24
#define MAX_LABELS	10
#define LABEL_TEXT	20

static int16_t ux_buf[MAX_POINTS], uy_buf[MAX_POINTS];
static int16_t xs[MAX_POINTS];		// a scanline's crossings
static uint8_t ring_start[MAX_RINGS + 1];

typedef struct {
	int16_t x, y;
	uint8_t rank, kind;
	char name[LABEL_TEXT + 1];
} label_t;
static label_t labels[MAX_LABELS];
static uint8_t label_n;
static int16_t box[MAX_LABELS][4];	// the names drawn: x0, y0, x1, y1 (map_label_hit)
static int boxes;

// The clip rectangle and the tile being drawn: tile units to pixels
static int cx0, cy0, cx1, cy1;
static int64_t tile_dx, tile_dy;	// the tile's corner from the view's middle, world units
static int unit_shift, px_shift;	// tile unit -> world (<<), world -> pixel (>>)
static int mid_x, mid_y;

static inline int to_px(int64_t world_from_mid, int mid)
{
	return mid + (int)(world_from_mid >> px_shift);
}

static void point(int32_t ux, int32_t uy, int32_t *x, int32_t *y)
{
	*x = to_px(tile_dx + ((int64_t)ux << unit_shift), mid_x);
	*y = to_px(tile_dy + ((int64_t)uy << unit_shift), mid_y);
}

// --- areas ---

static inline int32_t pxx(int i)
{
	return to_px(tile_dx + ((int64_t)ux_buf[i] << unit_shift), mid_x);
}

static inline int32_t pxy(int i)
{
	return to_px(tile_dy + ((int64_t)uy_buf[i] << unit_shift), mid_y);
}

static void fill_area(int n, int rings, color_t c)
{
	int32_t ymin = INT32_MAX, ymax = INT32_MIN, xmin = INT32_MAX, xmax = INT32_MIN;
	for (int i = 0; i < n; i++) {
		int32_t x = pxx(i), y = pxy(i);
		ymin = y < ymin ? y : ymin;
		ymax = y > ymax ? y : ymax;
		xmin = x < xmin ? x : xmin;
		xmax = x > xmax ? x : xmax;
	}
	if (ymax < cy0 || ymin >= cy1 || xmax < cx0 || xmin >= cx1)
		return;
	int y0 = ymin < cy0 ? cy0 : (int)ymin, y1 = ymax >= cy1 ? cy1 - 1 : (int)ymax;
	for (int y = y0; y <= y1; y++) {
		int k = 0;
		int64_t sy = 2 * (int64_t)y + 1;	// the pixel's middle, in half pixels
		for (int r = 0; r < rings; r++) {
			int a = ring_start[r], e = ring_start[r + 1];
			int32_t xa = pxx(e - 1), ya2 = pxy(e - 1);
			for (int i = a; i < e; i++) {
				int32_t xb = pxx(i), yb2 = pxy(i);
				int64_t ya = 2 * (int64_t)ya2, yb = 2 * (int64_t)yb2;
				if ((ya <= sy) != (yb <= sy)) {
					// single precision, clamped before it becomes an integer: the FPU does all of it, with no
					// 64-bit division or conversion (gotchas 13.12)
					float x = (float)xa + (float)(sy - ya) * (float)(xb - xa) / (float)(yb - ya);
					x = x < (float)(cx0 - 1) ? (float)(cx0 - 1) : x > (float)cx1 ? (float)cx1 : x;
					if (k < MAX_POINTS)
						xs[k++] = (int16_t)x;
				}
				xa = xb;
				ya2 = yb2;
			}
		}
		for (int i = 1; i < k; i++) {		// a few crossings: insertion sort
			int16_t v = xs[i];
			int j = i - 1;
			while (j >= 0 && xs[j] > v) {
				xs[j + 1] = xs[j];
				j--;
			}
			xs[j + 1] = v;
		}
		for (int i = 0; i + 1 < k; i += 2)
			if (xs[i + 1] > xs[i])
				gfx_hline(xs[i], y, xs[i + 1] - xs[i], c);
	}
}

static color_t area_color(uint8_t kind)
{
	switch (kind) {
	case MAP_K_LAND: return C_LAND;
	case MAP_K_WATER: return C_WATER;
	default: return C_GREEN;
	}
}

static void read_area(map_reader_t *r, uint8_t kind)
{
	int rings = map_u8(r), n = 0, kept = 0;
	bool fits = rings <= MAX_RINGS;
	for (int k = 0; k < rings && map_reader_more(r); k++) {
		uint32_t cnt = map_varint(r);
		int32_t ux = 0, uy = 0;
		if (fits)
			ring_start[kept] = (uint8_t)n;
		for (uint32_t i = 0; i < cnt && !r->bad; i++) {
			ux += map_svarint(r);
			uy += map_svarint(r);
			if (fits && n < MAX_POINTS && ux >= INT16_MIN && ux <= INT16_MAX && uy >= INT16_MIN && uy <= INT16_MAX) {
				ux_buf[n] = (int16_t)ux;
				uy_buf[n] = (int16_t)uy;
				n++;
			} else {
				fits = false;
			}
		}
		kept++;
	}
	if (!fits || r->bad || n < 3)
		return;			// a piece bigger than the pack's format allows: skipped, the rest still draws
	ring_start[kept] = (uint8_t)n;
	fill_area(n, kept, area_color(kind));
}

// --- lines ---

// A segment clipped to the rectangle grown by the pen (Liang-Barsky), then stepped
static void segment(int32_t ax, int32_t ay, int32_t bx, int32_t by, int pen, color_t c, uint16_t *dash)
{
	int g = pen;
	int64_t dx = (int64_t)bx - ax, dy = (int64_t)by - ay;
	float t0 = 0.0f, t1 = 1.0f;	// single precision: the FPU's (a pixel's error at most)
	const float p[4] = { (float)-dx, (float)dx, (float)-dy, (float)dy };
	const float q[4] = { (float)(ax - (cx0 - g)), (float)((cx1 + g) - ax), (float)(ay - (cy0 - g)), (float)((cy1 + g) - ay) };
	for (int i = 0; i < 4; i++) {
		if (p[i] == 0.0f) {
			if (q[i] < 0.0f)
				return;
		} else {
			float t = q[i] / p[i];
			if (p[i] < 0.0f) {
				if (t > t0)
					t0 = t;
			} else if (t < t1) {
				t1 = t;
			}
		}
	}
	if (t0 > t1)
		return;
	int x0 = (int)(ax + t0 * (float)dx), y0 = (int)(ay + t0 * (float)dy);
	int x1 = (int)(ax + t1 * (float)dx), y1 = (int)(ay + t1 * (float)dy);
	int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
	int ex = x1 > x0 ? x1 - x0 : x0 - x1, ey = y1 > y0 ? y0 - y1 : y1 - y0;
	int err = ex + ey, h = pen / 2;
	for (;;) {
		bool on = dash == NULL || ((*dash)++ % 6u) < 4u;
		if (on) {
			if (pen <= 1)
				gfx_pixel(x0, y0, c);
			else
				gfx_fill(x0 - h, y0 - h, pen, pen, c);
		}
		if (x0 == x1 && y0 == y1)
			break;
		int e2 = 2 * err;
		if (e2 >= ey) {
			err += ey;
			x0 += sx;
		}
		if (e2 <= ex) {
			err += ex;
			y0 += sy;
		}
	}
}

typedef struct {
	int pen;		// 0: not drawn at this zoom
	color_t c;
	bool dash;
} stroke_t;

// A line kind's stroke at zoom z. casing: the outline pass under a road wide enough for one
static stroke_t style(uint8_t kind, int z, bool casing)
{
	stroke_t s = { 0, C_CASING, false };
	int w = 0;
	color_t fill = C_WHITE;
	switch (kind) {
	case MAP_K_RIVER:
		if (!casing)
			s = (stroke_t){ z >= 13 ? 2 : 1, C_WATER, false };
		return s;
	case MAP_K_BORDER_PROVINCE:
		if (!casing && z >= 6)
			s = (stroke_t){ 1, C_BORDER, true };
		return s;
	case MAP_K_BORDER_COUNTRY:
		if (!casing)
			s = (stroke_t){ z >= 6 ? 2 : 1, C_BORDER, false };
		return s;
	case MAP_K_MOTORWAY: w = z < 7 ? 1 : z < 10 ? 2 : z < 13 ? 3 : z < 15 ? 4 : 5; fill = C_MOTORWAY; break;
	case MAP_K_TRUNK: w = z < 8 ? 1 : z < 11 ? 2 : z < 14 ? 3 : 4; fill = C_TRUNK; break;
	case MAP_K_PRIMARY: w = z < 6 ? 0 : z < 9 ? 1 : z < 12 ? 2 : z < 14 ? 3 : 4; fill = C_PRIMARY; break;
	case MAP_K_SECONDARY: w = z < 8 ? 0 : z < 12 ? 1 : z < 14 ? 3 : 4; fill = C_SECONDARY; break;
	case MAP_K_TERTIARY: w = z < 11 ? 0 : z < 13 ? 1 : z < 16 ? 3 : 4; break;
	case MAP_K_STREET: w = z < 13 ? 0 : z < 14 ? 1 : z < 17 ? 3 : 4; break;
	default: return s;
	}
	if (w == 0)
		return s;
	if (w <= 2) {		// too thin for an outline: one pass, in a color that shows on the land
		if (!casing) {
			bool pale = kind <= MAP_K_SECONDARY;
			s = (stroke_t){ w, pale ? C_CASING : fill, false };
		}
		return s;
	}
	s.pen = casing ? w : w - 2;
	s.c = casing ? C_CASING : fill;
	return s;
}

static void read_line(map_reader_t *r, uint8_t kind, int z, bool casing)
{
	stroke_t s = style(kind, z, casing);
	uint32_t n = map_varint(r);
	int32_t ux = 0, uy = 0, lx = 0, ly = 0;
	uint16_t dash = 0;
	for (uint32_t i = 0; i < n && !r->bad; i++) {
		ux += map_svarint(r);
		uy += map_svarint(r);
		if (s.pen == 0)
			continue;
		int32_t x, y;
		point(ux, uy, &x, &y);
		if (i > 0 && (x != lx || y != ly || n == 2))
			segment(lx, ly, x, y, s.pen, s.c, s.dash ? &dash : NULL);
		lx = x;
		ly = y;
	}
}

// --- labels ---

static bool label_shown(uint8_t kind, uint8_t rank, int z)
{
	switch (kind) {
	case MAP_K_CITY: return rank <= (unsigned)(z * 2);
	case MAP_K_TOWN: return z >= 7;
	default: return z >= 12;	// suburbs and villages
	}
}

static void read_label(map_reader_t *r, uint8_t kind, int z)
{
	int16_t ux = map_s16(r), uy = map_s16(r);
	uint8_t rank = map_u8(r), n = map_u8(r);
	char name[LABEL_TEXT + 1];
	uint8_t take = n > LABEL_TEXT ? LABEL_TEXT : n;
	map_bytes(r, name, take);
	for (uint8_t i = take; i < n; i++)
		map_u8(r);
	name[take] = '\0';
	if (r->bad || !label_shown(kind, rank, z))
		return;
	int32_t x, y;
	point(ux, uy, &x, &y);
	if (x < cx0 || x >= cx1 || y < cy0 || y >= cy1)
		return;
	// Keep the best ranked: a full table drops its worst for a better one
	int slot = label_n < MAX_LABELS ? label_n++ : -1;
	if (slot < 0) {
		int worst = 0;
		for (int i = 1; i < MAX_LABELS; i++)
			if (labels[i].rank > labels[worst].rank)
				worst = i;
		if (labels[worst].rank <= rank)
			return;
		slot = worst;
	}
	label_t *l = &labels[slot];
	l->x = (int16_t)x;
	l->y = (int16_t)y;
	l->rank = rank;
	l->kind = kind;
	memcpy(l->name, name, take + 1u);
}

void map_text_halo(const font_t *f, int x, int y, const char *s, color_t fg, color_t halo)
{
	static const int8_t d[4][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
	for (int i = 0; i < 4; i++)
		gfx_text(f, x + d[i][0], y + d[i][1], s, halo);
	gfx_text(f, x, y, s, fg);
}

bool map_label_hit(int x0, int y0, int x1, int y1)
{
	for (int b = 0; b < boxes; b++)
		if (!(x1 < box[b][0] || x0 > box[b][2] || y1 < box[b][1] || y0 > box[b][3]))
			return true;
	return false;
}

static void draw_labels(void)
{
	boxes = 0;
	for (int i = 1; i < label_n; i++) {		// best rank first
		label_t v = labels[i];
		int j = i - 1;
		while (j >= 0 && labels[j].rank > v.rank) {
			labels[j + 1] = labels[j];
			j--;
		}
		labels[j + 1] = v;
	}
	const font_t *f = ui_layout.small;
	for (int i = 0; i < label_n; i++) {
		const label_t *l = &labels[i];
		bool dot = l->kind != MAP_K_SUBURB;
		int w = gfx_text_width(f, l->name), h = f->h;
		int x = dot ? l->x + 3 : l->x - w / 2, y = l->y - h / 2;
		if (x + w > cx1)
			x = dot ? l->x - 3 - w : cx1 - w;
		if (x < cx0)
			x = cx0;
		bool clear = y + h < cy1 - 9;	// the bottom row is the scale bar's and the attribution's
		for (int j = 0; j < i && clear; j++)
			clear = strcmp(labels[j].name, l->name) != 0;	// one name once (OSM has a node per part)
		for (int b = 0; b < boxes && clear; b++)
			clear = x + w < box[b][0] || x > box[b][2] || y + h < box[b][1] || y > box[b][3];
		if (!clear)
			continue;
		if (dot)
			gfx_fill(l->x - 1, l->y - 1, 3, 3, MAP_C_TEXT);
		map_text_halo(f, x, y, l->name, MAP_C_TEXT, MAP_C_HALO);
		box[boxes][0] = (int16_t)(x - 2);
		box[boxes][1] = (int16_t)(y - 1);
		box[boxes][2] = (int16_t)(x + w + 2);
		box[boxes][3] = (int16_t)(y + h + 1);
		boxes++;
	}
}

// --- the view ---

bool map_to_screen(const map_view_t *v, uint32_t wx, uint32_t wy, int *sx, int *sy)
{
	int sh = 24 - v->zoom;
	*sx = v->x + v->w / 2 + (int)(((int64_t)wx - v->cx) >> sh);
	*sy = v->y + v->h / 2 + (int)(((int64_t)wy - v->cy) >> sh);
	return *sx >= v->x && *sx < v->x + v->w && *sy >= v->y && *sy < v->y + v->h;
}

// One group of every tile in view
static bool draw_group(const map_pack_t *p, map_read_fn read, int l, const map_view_t *v, uint8_t g, bool casing)
{
	const map_level_t *lv = &p->level[l];
	int ts = 32 - lv->zoom;
	int64_t half_w = (int64_t)(v->w / 2 + 8) << px_shift, half_h = (int64_t)(v->h / 2 + 8) << px_shift;
	int64_t ax = (int64_t)v->cx - half_w, bx = (int64_t)v->cx + half_w;
	int64_t ay = (int64_t)v->cy - half_h, by = (int64_t)v->cy + half_h;
	ax = ax < 0 ? 0 : ax;
	ay = ay < 0 ? 0 : ay;
	int64_t tx0 = ax >> ts, tx1 = bx >> ts, ty0 = ay >> ts, ty1 = by >> ts;
	bool any = false;
	for (int64_t ty = ty0; ty <= ty1; ty++) {
		for (int64_t tx = tx0; tx <= tx1; tx++) {
			uint32_t off, len, a, e;
			if (!map_tile(p, read, l, (uint32_t)tx, (uint32_t)ty, &off, &len) || !map_group(read, off, len, g, &a, &e))
				continue;
			any = true;
			tile_dx = (tx << ts) - (int64_t)v->cx;
			tile_dy = (ty << ts) - (int64_t)v->cy;
			map_reader_t r;
			map_reader_init(&r, read, a, e);
			while (map_reader_more(&r)) {
				uint8_t kind = map_u8(&r);
				if (g == MAP_G_AREAS)
					read_area(&r, kind);
				else if (g == MAP_G_LABELS)
					read_label(&r, kind, v->zoom);
				else
					read_line(&r, kind, v->zoom, casing);
			}
		}
	}
	return any;
}

bool map_draw(const map_pack_t *p, map_read_fn read, const map_view_t *v)
{
	cx0 = v->x;
	cy0 = v->y;
	cx1 = v->x + v->w;
	cy1 = v->y + v->h;
	mid_x = v->x + v->w / 2;
	mid_y = v->y + v->h / 2;
	px_shift = 24 - v->zoom;
	gfx_clip(v->x, v->y, v->w, v->h);
	// Sea where the pack draws land, else land (a city pack without a coastline)
	gfx_fill(v->x, v->y, v->w, v->h, (p->flags & MAP_FLAG_SEA) ? C_WATER : C_LAND);
	int l = map_level_for(p, v->zoom, v->cx, v->cy);
	bool any = false;
	if (l >= 0) {
		unit_shift = 32 - p->level[l].zoom - MAP_EXTENT_SHIFT;
		label_n = 0;
		boxes = 0;
		any = draw_group(p, read, l, v, MAP_G_AREAS, false);
		draw_group(p, read, l, v, MAP_G_LINES, false);
		draw_group(p, read, l, v, MAP_G_ROADS, true);
		draw_group(p, read, l, v, MAP_G_ROADS, false);
		draw_group(p, read, l, v, MAP_G_LABELS, false);
		draw_labels();
	}
	gfx_clip_off();
	return any;
}
#endif
