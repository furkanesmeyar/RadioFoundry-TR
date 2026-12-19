// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// Tools > Map (docs/spec/map.md 5): the map pack in the data flash, around our position. Up / Down (the knob) zoom, 2 4 6 8
// move a third of the screen, 5 comes back to our position, 0 to where the pack opens. A scale bar, our position as a
// blue dot, and the pack's attribution. Without a pack it says how to load one. The APRS stations heard with a
// position are a layer over it (5.1): # picks them one by one, OK opens the one picked, 7 hides the layer.
#include "config.h"
#if CONFIG_MAP
#include <string.h>
#include "ui_nav.h"
#include "fmt.h"
#include "i18n.h"
#include "map_draw.h"
#if CONFIG_APRS_RX
#include "ui_svc_aprs.h"
#endif

static map_pack_t pack;
static bool have_pack;
static map_view_t view;
static bool have_me;
static uint32_t me_x, me_y;
// The view follows our position (5.2): on from opening on it and from 5, off when the keys move the view away
static bool follow;
// The last whole draw (map_draw_screen keeps its pixels while nothing on the map changed)
static uint32_t drawn_sig, drawn_strips, drawn_hints;
static bool drawn_valid;

#if CONFIG_APRS_RX
#define C_STATION	RGB565(0xD0, 0x1C, 0x5B)	// a station heard lately
#define C_STATION_OLD	RGB565(0x9A, 0x9A, 0x9A)	// its position older than STATION_OLD_MS (the roads' casing gray)
#define STATION_OLD_MS	(30u * 60u * 1000u)
static bool layer_off;
static char picked[AX25_CALL_LEN + 4];	// the station # picked ("": none); kept by its call, the table moves
static char focus[AX25_CALL_LEN + 4];	// ui_map_show: the station the screen opens on

void ui_map_show(const char *call)
{
	str_copy(focus, sizeof focus, call);
	ui_push(SCR_MAP, 0);
}
#endif

static bool read_area(uint32_t off, void *buf, uint32_t len)
{
	return ui_svc_map_read(off, buf, len);
}

// Our position: the GPS fix, else the fixed position of Settings > Location
static bool my_position(uint32_t *x, uint32_t *y)
{
	ui_position_t p;
	if (ui_svc_position(&p) && p.fix) {
		map_world(p.lon_e7, p.lat_e7, x, y);
		return true;
	}
#if CONFIG_POSITION
	int32_t lat = ui_svc_setting_get(UI_SET_POS_FIXED_LAT), lon = ui_svc_setting_get(UI_SET_POS_FIXED_LON);
	if (lat != 0 || lon != 0) {
		map_world(lon, lat, x, y);
		return true;
	}
#endif
	return false;
}

static void go_home_view(void)
{
	map_world(pack.lon_e7, pack.lat_e7, &view.cx, &view.cy);
	view.zoom = pack.zoom < MAP_VIEW_ZOOM_MIN ? MAP_VIEW_ZOOM_MIN : pack.zoom > MAP_VIEW_ZOOM_MAX ? MAP_VIEW_ZOOM_MAX :
		pack.zoom;
}

static void map_enter(void)
{
	drawn_valid = false;
#if CONFIG_APRS_RX
	str_copy(picked, sizeof picked, focus);
	focus[0] = '\0';
#endif
	have_pack = map_open(&pack, read_area, ui_svc_map_size());
	if (!have_pack)
		return;
	go_home_view();
	have_me = my_position(&me_x, &me_y);
	follow = have_me;
	if (have_me) {
		view.cx = me_x;
		view.cy = me_y;
		view.zoom = 12;
	}
#if CONFIG_APRS_RX
	aprs_station_t s;
	if (picked[0] && ui_svc_aprs_station_find(picked, &s) && s.has_pos) {
		map_world(s.lon, s.lat, &view.cx, &view.cy);	// opened from the station's page: on it
		view.zoom = 13;
		follow = false;
		layer_off = false;
	}
#endif
}

#if CONFIG_APRS_RX
// The station's icon from its APRS symbol (APRS 1.0.1 appendix 2; the code, either table): 9 x 9 pictures in the
// style of the menu icons, a row a word, bit 8 the left pixel
enum { MK_DOT, MK_CAR, MK_TRUCK, MK_BIKE, MK_PERSON, MK_HOUSE, MK_TOWER, MK_IGATE, MK_WEATHER, MK_BOAT, MK_PLANE, MK_BALLOON, MK_COUNT };

static const uint16_t marks[MK_COUNT][9] = {
	[MK_DOT] = { 0x000, 0x038, 0x07C, 0x0FE, 0x0FE, 0x0FE, 0x07C, 0x038, 0x000 },
	[MK_CAR] = { 0x000, 0x078, 0x094, 0x1FF, 0x1FF, 0x1FF, 0x0C6, 0x0C6, 0x000 },
	[MK_TRUCK] = { 0x000, 0x1F8, 0x1FA, 0x1F9, 0x1FF, 0x1FF, 0x0CC, 0x0CC, 0x000 },
	[MK_BIKE] = { 0x000, 0x004, 0x00C, 0x078, 0x0D6, 0x129, 0x129, 0x0C6, 0x000 },
	[MK_PERSON] = { 0x038, 0x038, 0x010, 0x0FE, 0x010, 0x010, 0x028, 0x044, 0x082 },
	[MK_HOUSE] = { 0x010, 0x038, 0x07C, 0x0FE, 0x1FF, 0x0C6, 0x0D6, 0x0D6, 0x0FE },
	[MK_TOWER] = { 0x111, 0x0BA, 0x129, 0x028, 0x07C, 0x044, 0x0BA, 0x082, 0x1FF },
	[MK_IGATE] = { 0x010, 0x038, 0x06C, 0x0D6, 0x193, 0x0D6, 0x06C, 0x038, 0x010 },
	[MK_WEATHER] = { 0x000, 0x038, 0x07C, 0x0FE, 0x1FF, 0x1FF, 0x0FE, 0x054, 0x0A8 },
	[MK_BOAT] = { 0x010, 0x018, 0x01C, 0x01E, 0x010, 0x1FF, 0x0FE, 0x07C, 0x000 },
	[MK_PLANE] = { 0x010, 0x010, 0x038, 0x0FE, 0x1FF, 0x010, 0x010, 0x038, 0x07C },
	[MK_BALLOON] = { 0x07C, 0x0FE, 0x0FE, 0x0FE, 0x07C, 0x038, 0x010, 0x028, 0x038 },
};

static uint8_t marker_kind(const aprs_station_t *s)
{
	static const struct { const char *codes; uint8_t mk; } by_code[] = {
		{ ">ajP", MK_CAR },		// car, ambulance, jeep, police
		{ "kuvfRU", MK_TRUCK },		// truck, 18-wheeler, van, fire truck, RV, bus
		{ "<b", MK_BIKE },		// motorcycle, bicycle
		{ "[", MK_PERSON },		// a person on foot
		{ "-y,", MK_HOUSE },		// house, yagi at a house, Scouts
		{ "#r", MK_TOWER },		// digipeater, repeater
		{ "&I", MK_IGATE },		// gateway (iGate), TCP/IP
		{ "_W", MK_WEATHER },		// weather station, National Weather Service
		{ "YsC", MK_BOAT },		// yacht, ship, canoe
		{ "^'X", MK_PLANE },		// aircraft, small aircraft, helicopter
		{ "O", MK_BALLOON },
	};
	if (s->sym_code == '\0')
		return MK_DOT;
	for (unsigned i = 0; i < sizeof by_code / sizeof by_code[0]; i++)
		if (strchr(by_code[i].codes, s->sym_code) != NULL)
			return by_code[i].mk;
	return MK_DOT;
}

// An icon centered on x, y in a white outline (every pixel next to it), so it shows on every map color
static void draw_marker(int x, int y, uint8_t kind, color_t c)
{
	const uint16_t *m = marks[kind];
	int x0 = x - 4, y0 = y - 4;
	for (int r = -1; r <= 9; r++) {
		for (int b = -1; b <= 9; b++) {
			bool on = false;
			for (int dr = -1; dr <= 1 && !on; dr++)
				for (int db = -1; db <= 1 && !on; db++) {
					int rr = r + dr, bb = b + db;
					on = rr >= 0 && rr < 9 && bb >= 0 && bb < 9 && (m[rr] >> (8 - bb)) & 1u;
				}
			if (on)
				gfx_pixel(x0 + b, y0 + r, MAP_C_HALO);
		}
	}
	for (int r = 0; r < 9; r++)
		for (int b = 0; b < 9; b++)
			if ((m[r] >> (8 - b)) & 1u)
				gfx_pixel(x0 + b, y0 + r, c);
}

// The stations with a position in view, their calls beside them where there is room; the picked one ringed
static void draw_stations(void)
{
	int16_t boxes[12][4];
	int nb = 0;
	const font_t *f = ui_layout.tiny;
	uint8_t n = ui_svc_aprs_station_count();
	for (int pass = 0; pass < 2; pass++) {		// the picked one last, on top
		for (uint8_t i = 0; i < n; i++) {
			aprs_station_t s;
			if (!ui_svc_aprs_station(i, &s) || !s.has_pos)
				continue;
			bool sel = picked[0] && strcmp(s.call, picked) == 0;
			if (sel != (pass == 1))
				continue;
			uint32_t wx, wy;
			int x, y;
			map_world(s.lon, s.lat, &wx, &wy);
			if (!map_to_screen(&view, wx, wy, &x, &y))
				continue;
			bool old = ui_st.now_ms - s.pos_ms > STATION_OLD_MS;
			if (sel) {
				gfx_rect(x - 7, y - 7, 15, 15, MAP_C_TEXT);
				gfx_rect(x - 6, y - 6, 13, 13, MAP_C_HALO);
			}
			draw_marker(x, y, marker_kind(&s), old ? C_STATION_OLD : C_STATION);
			int w = gfx_text_width(f, s.call), lx = x + 7, ly = y - f->h / 2;
			if (lx + w > view.x + view.w)
				lx = x - 7 - w;
			bool clear = sel;
			if (!clear) {
				clear = nb < 12 && !map_label_hit(lx, ly, lx + w, ly + f->h);
				for (int b = 0; b < nb && clear; b++)
					clear = lx + w < boxes[b][0] || lx > boxes[b][2] || ly + f->h < boxes[b][1] ||
						ly > boxes[b][3];
			}
			if (clear) {
				map_text_halo(f, lx, ly, s.call, MAP_C_TEXT, MAP_C_HALO);
				if (nb < 12) {
					boxes[nb][0] = (int16_t)(lx - 1);
					boxes[nb][1] = (int16_t)(ly - 1);
					boxes[nb][2] = (int16_t)(lx + w + 1);
					boxes[nb][3] = (int16_t)(ly + f->h + 1);
					nb++;
				}
			}
		}
	}
}

// The picked station's strip over the map's bottom: its call, how far and which way from us, how old its position is.
// Returns the strip's top (the scale bar goes above it), or the map's bottom without one
static int draw_picked(void)
{
	aprs_station_t s;
	int bottom = view.y + view.h;
	if (!picked[0] || !ui_svc_aprs_station_find(picked, &s) || !s.has_pos)
		return bottom;
	const font_t *f = ui_layout.small;
	int top = bottom - f->h - 2;
	gfx_fill(view.x, top, view.w, bottom - top, MAP_C_HALO);
	gfx_hline(view.x, top, view.w, MAP_C_TEXT);
	char buf[48], age[16];
	sbuf_t b;
	sb_init(&b, buf, sizeof buf);
	sb_str(&b, s.call);
	uint32_t m;
	uint16_t deg;
	if (ui_svc_aprs_range(&s, &m, &deg)) {
		sb_str(&b, " ");
		sb_range(&b, m, deg);
	}
	ui_sb_age(age, sizeof age, ui_st.now_ms - s.pos_ms);
	int aw = gfx_text_width(f, age);
	// The age gives way first: the call and how far matter more on a narrow screen
	bool with_age = gfx_text_width(f, buf) + aw + 4 <= view.w;
	char fit[48];
	gfx_text_fit(f, buf, with_age ? view.w - aw - 4 : view.w - 2, fit, sizeof fit);
	gfx_text(f, view.x + 1, top + 2, fit, MAP_C_TEXT);
	if (with_age)
		gfx_text(f, view.x + view.w - aw - 1, top + 2, age, MAP_C_TEXT);
	return top;
}

// # : the next station with a position, the nearest to where the walk started first, and the screen on it. The walk
// keeps its start, so the order holds while the screen follows the picks
static bool pick_next(void)
{
	static uint32_t walk_x, walk_y;
	static uint64_t picked_d;			// the picked one's distance from the start
	aprs_station_t s;
	bool have = picked[0] && ui_svc_aprs_station_find(picked, &s) && s.has_pos;
	if (!have) {
		walk_x = view.cx;
		walk_y = view.cy;
	}
	uint64_t best = UINT64_MAX, first = UINT64_MAX;
	int best_i = -1, first_i = -1;
	uint8_t n = ui_svc_aprs_station_count();
	for (uint8_t i = 0; i < n; i++) {
		if (!ui_svc_aprs_station(i, &s) || !s.has_pos)
			continue;
		uint32_t wx, wy;
		map_world(s.lon, s.lat, &wx, &wy);
		int64_t dx = ((int64_t)wx - walk_x) >> 8, dy = ((int64_t)wy - walk_y) >> 8;
		uint64_t d = (uint64_t)(dx * dx + dy * dy) * 256u + i;	// + i: no two alike
		if (d < first) {
			first = d;
			first_i = i;
		}
		if (have && d > picked_d && d < best) {
			best = d;
			best_i = i;
		}
	}
	if (first_i < 0) {
		picked[0] = '\0';
		ui_toast(TR(MAP_TOAST_NO_STATIONS, "No APRS stations with a position"));
		return true;
	}
	if (best_i < 0) {		// none past the picked one: back to the nearest
		best_i = first_i;
		best = first;
	}
	if (ui_svc_aprs_station((uint8_t)best_i, &s)) {
		str_copy(picked, sizeof picked, s.call);
		map_world(s.lon, s.lat, &view.cx, &view.cy);
		follow = false;
	}
	picked_d = best;
	layer_off = false;
	ui_dirty();
	return true;
}
#endif

// The scale bar: the longest round distance (1, 2, 5 x 10^n m) that fits in a quarter of the width
static void draw_scale(int x, int y, int max_px)
{
	float m_per_px = map_metres_per_unit(view.cy) * (float)(1u << (24 - view.zoom));
	static const uint32_t steps[] = { 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000,
		200000, 500000, 1000000 };
	uint32_t best = 0;
	int len = 0;
	for (unsigned i = 0; i < sizeof steps / sizeof steps[0]; i++) {
		int l = (int)((float)steps[i] / m_per_px);
		if (l <= max_px && l >= 8) {
			best = steps[i];
			len = l;
		}
	}
	if (best == 0)
		return;
	char buf[12];
	sbuf_t b;
	sb_init(&b, buf, sizeof buf);
	if (best >= 1000) {
		sb_u32(&b, best / 1000u, 1);
		sb_str(&b, " km");
	} else {
		sb_u32(&b, best, 1);
		sb_str(&b, " m");
	}
	const font_t *f = ui_layout.tiny;
	gfx_fill(x, y - 3, len + 1, 2, MAP_C_HALO);
	gfx_fill(x, y - 2, len, 1, MAP_C_TEXT);
	gfx_fill(x, y - 5, 1, 4, MAP_C_TEXT);
	gfx_fill(x + len - 1, y - 5, 1, 4, MAP_C_TEXT);
	map_text_halo(f, x + len + 3, y - f->h + 1, buf, MAP_C_TEXT, MAP_C_HALO);
}

static const char *picked_hint(void)
{
#if CONFIG_APRS_RX
	if (picked[0] && !layer_off)
		return TR(MAP_HINT_PICKED, "OK open  # next  Back");
#endif
	return TR(MAP_HINT, "Up Dn zoom  2468 move  Back");
}

// What the map part of the screen shows: when none of it changed since this screen drew last, a redraw (the status
// strip's, dual watch's view changes: several a second) keeps the map's pixels and repaints the strip and the hint
// row only. A whole draw takes about a quarter of a second on the radio (the pack is read from the data flash)

static uint32_t mix(uint32_t h, uint32_t v)
{
	return (h ^ v) * 16777619u;
}

// Our position again, each draw (the screen redraws at least once a second): a moving GPS fix moves our dot, and the
// view with it while it follows (5.2). The view moves once we are 2 pixels from its middle, so a fix that wanders a
// little at rest doesn't redraw the map every second
static void track_me(void)
{
	have_me = my_position(&me_x, &me_y);
	if (!follow || !have_me)
		return;
	int64_t slack = (int64_t)2 << (24 - view.zoom);
	int64_t dx = (int64_t)me_x - view.cx, dy = (int64_t)me_y - view.cy;
	if (dx > slack || dx < -slack || dy > slack || dy < -slack) {
		view.cx = me_x;
		view.cy = me_y;
	}
}

static uint32_t content_sig(void)
{
	uint32_t h = 2166136261u;
	h = mix(h, view.cx);
	h = mix(h, view.cy);
	h = mix(h, view.zoom);
	h = mix(h, (uint32_t)gfx_width() << 16 | (uint32_t)gfx_height());
	h = mix(h, have_me ? me_x >> (24 - view.zoom) : 0u);	// our dot's pixel: a smaller move draws the same
	h = mix(h, have_me ? me_y >> (24 - view.zoom) : 1u);
	h = mix(h, (uint32_t)(uintptr_t)ui_st.toast);	// a toast may cover the map: its end needs the map again
	h = mix(h, ui_st.banner.kind);
	h = mix(h, (uint32_t)ui_st.volbar);
	h = mix(h, ui_col.bg);				// the theme
#if CONFIG_APRS_RX
	h = mix(h, layer_off);
	for (const char *c = picked; *c; c++)
		h = mix(h, (uint8_t)*c);
	if (!layer_off) {
		bool any = false;
		uint8_t n = ui_svc_aprs_station_count();
		for (uint8_t i = 0; i < n; i++) {
			aprs_station_t s;
			if (ui_svc_aprs_station(i, &s) && s.has_pos) {
				h = mix(h, (uint32_t)s.lat);
				h = mix(h, (uint32_t)s.lon);
				h = mix(h, s.pos_ms);
				any = true;
			}
		}
		if (any)
			h = mix(h, ui_st.now_ms / 60000u);	// ages: the strip's, and gray after 30 minutes
	}
#endif
	return h;
}

static void map_draw_screen(void)
{
	int bottom = gfx_height() - ui_layout.small->h - 2;
	if (have_pack)
		track_me();
	uint32_t sig = have_pack ? content_sig() : 0u;
	// Another screen drew in between (the counters moved past this screen's own draw): the map is gone, draw it all
	bool keep = have_pack && drawn_valid && sig == drawn_sig && ui_strip_draws == drawn_strips &&
		ui_hint_draws == drawn_hints;
	if (keep) {
		gfx_fill(0, 0, gfx_width(), view.y, ui_col.bg);
		gfx_fill(0, bottom, gfx_width(), gfx_height() - bottom, ui_col.bg);
		ui_draw_top(ui_view(), &ui_st, TR(MAP_TITLE, "Map"), pack.name);
		ui_draw_bottom(&ui_st, picked_hint());
		ui_draw_banner(&ui_st);
		drawn_strips = ui_strip_draws;
		drawn_hints = ui_hint_draws;
		return;
	}
	gfx_clear(ui_col.bg);
	int top = ui_draw_top(ui_view(), &ui_st, TR(MAP_TITLE, "Map"), have_pack ? pack.name : NULL);
	if (!have_pack) {
		const font_t *f = ui_layout.small;
		int y = top + 4;
		gfx_text(f, 0, y, TR(MAP_EMPTY_NO_MAP, "No map loaded"), ui_col.warn);
		y += f->h + 2;
		gfx_text(f, 0, y, TR(MAP_BODY_HOW_TO_LOAD, "Load one with rfmap"), ui_col.dim);
		ui_draw_bottom(&ui_st, TR(HINT_BACK, "Back"));
		ui_draw_banner(&ui_st);
		return;
	}
	view.x = 0;
	view.y = top;
	view.w = gfx_width();
	view.h = bottom - top;
	map_draw(&pack, read_area, &view);
	gfx_clip(view.x, view.y, view.w, view.h);
	// Our position: a blue dot in a white ring, as on the web maps
	int sx, sy;
	if (have_me && map_to_screen(&view, me_x, me_y, &sx, &sy)) {
		gfx_fill(sx - 3, sy - 2, 7, 5, MAP_C_HALO);
		gfx_fill(sx - 2, sy - 3, 5, 7, MAP_C_HALO);
		gfx_fill(sx - 2, sy - 1, 5, 3, MAP_C_ME);
		gfx_fill(sx - 1, sy - 2, 3, 5, MAP_C_ME);
	}
	int map_bottom = view.y + view.h;
#if CONFIG_APRS_RX
	if (!layer_off) {
		draw_stations();
		map_bottom = draw_picked();
	}
#endif
	// The middle: a small cross, what a long 5 makes our position (not over our dot when we are there)
	int mx = view.x + view.w / 2, my = view.y + view.h / 2;
	bool me_here = have_me && map_to_screen(&view, me_x, me_y, &sx, &sy) && sx >= mx - 2 && sx <= mx + 2 &&
		sy >= my - 2 && sy <= my + 2;
	if (!me_here) {
		gfx_fill(mx - 4, my - 1, 9, 3, MAP_C_HALO);
		gfx_fill(mx - 1, my - 4, 3, 9, MAP_C_HALO);
		gfx_fill(mx - 3, my, 7, 1, MAP_C_TEXT);
		gfx_fill(mx, my - 3, 1, 7, MAP_C_TEXT);
	}
	draw_scale(view.x + 3, map_bottom - 2, view.w / 3);
	if (pack.flags & MAP_FLAG_OSM) {
		const font_t *f = ui_layout.tiny;
		const char *osm = "(c)OSM";
		map_text_halo(f, view.x + view.w - gfx_text_width(f, osm) - 2, map_bottom - f->h - 1, osm,
			      MAP_C_TEXT, MAP_C_HALO);
	}
	gfx_clip_off();
	ui_draw_bottom(&ui_st, picked_hint());
	ui_draw_banner(&ui_st);
	drawn_sig = sig;
	drawn_valid = true;
	drawn_strips = ui_strip_draws;
	drawn_hints = ui_hint_draws;
}

static bool map_key(const input_event_t *ev)
{
	if (!have_pack)
		return false;
#if CONFIG_POSITION
	// A long 5: the middle of the screen becomes the fixed position (Settings > Location), the radio without a GPS
	// sets where it is by looking at the map; APRS and DMR send it from then on
	if (ev->gesture == GESTURE_LONG && ev->action == ACT_DIGIT_5) {
		int32_t lon, lat;
		map_lonlat(view.cx, view.cy, &lon, &lat);
		ui_svc_setting_set(UI_SET_POS_FIXED_LAT, lat);
		ui_svc_setting_set(UI_SET_POS_FIXED_LON, lon);
		have_me = my_position(&me_x, &me_y);
		follow = false;
		ui_toast(TR(MAP_TOAST_POSITION_SET, "Fixed position set here"));
		ui_dirty();
		return true;
	}
#endif
#if CONFIG_APRS_RX
	if (ev->gesture == GESTURE_PRESS && ev->action == ACT_CONTEXT)
		return pick_next();
	if (ev->gesture == GESTURE_PRESS && ev->action == ACT_DIGIT_7) {	// * is the Quick menu's everywhere
		layer_off = !layer_off;
		ui_toast(layer_off ? TR(MAP_TOAST_STATIONS_HIDDEN, "APRS stations hidden") :
			TR(MAP_TOAST_STATIONS_SHOWN, "APRS stations shown"));
		ui_dirty();
		return true;
	}
	if (ev->gesture == GESTURE_PRESS && ev->action == ACT_SELECT && picked[0] && !layer_off) {
		ui_aprs_open_station(picked);
		return true;
	}
	if (ev->gesture == GESTURE_PRESS && ev->action == ACT_BACK && picked[0] && !layer_off) {
		picked[0] = '\0';	// Back lets go of the station first, then leaves
		ui_dirty();
		return true;
	}
#endif
	int zoom = 0;
	if (ev->action == ACT_ENC_STEP)
		zoom = ev->value > 0 ? 1 : ev->value < 0 ? -1 : 0;
	else if (ev->gesture != GESTURE_PRESS && ev->gesture != GESTURE_REPEAT)
		return false;
	else if (ev->action == ACT_NAV_UP || ev->action == ACT_DIGIT_3)
		zoom = 1;
	else if (ev->action == ACT_NAV_DOWN || ev->action == ACT_DIGIT_1)
		zoom = -1;
	if (zoom != 0) {
		int z = view.zoom + zoom;
		view.zoom = (uint8_t)(z < MAP_VIEW_ZOOM_MIN ? MAP_VIEW_ZOOM_MIN : z > MAP_VIEW_ZOOM_MAX ? MAP_VIEW_ZOOM_MAX : z);
		ui_dirty();
		return true;
	}
	// A third of the screen a press, in world units at this zoom
	int64_t step_x = (int64_t)(view.w / 3) << (24 - view.zoom), step_y = (int64_t)(view.h / 3) << (24 - view.zoom);
	int64_t x = view.cx, y = view.cy;
	switch (ev->action) {
	case ACT_DIGIT_2: y -= step_y; break;
	case ACT_DIGIT_8: y += step_y; break;
	case ACT_DIGIT_4: case ACT_NAV_LEFT: x -= step_x; break;
	case ACT_DIGIT_6: case ACT_NAV_RIGHT: x += step_x; break;
	case ACT_DIGIT_5:
		have_me = my_position(&me_x, &me_y);
		if (!have_me) {
			ui_toast(TR(MAP_TOAST_NO_POSITION, "No position: set one in Settings > Location"));
			return true;
		}
		x = me_x;
		y = me_y;
		break;
	case ACT_DIGIT_0: go_home_view(); follow = false; ui_dirty(); return true;
	default: return false;
	}
	follow = ev->action == ACT_DIGIT_5;	// 5 follows us again, a move lets go
	const int64_t top = 0xFFFFFFFFll;
	view.cx = (uint32_t)(x < 0 ? 0 : x > top ? top : x);
	view.cy = (uint32_t)(y < 0 ? 0 : y > top ? top : y);
	ui_dirty();
	return true;
}

const ui_scr_def_t ui_map_screen = {
	.name = "map", .flags = SF_FIELD, .key = map_key, .draw = map_draw_screen, .enter = map_enter,
};

#endif
