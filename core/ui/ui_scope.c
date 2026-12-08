// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// Tools > Scope (docs/spec/scope.md): the band scope. The radio core sweeps a span (core/radio/scope.c) while this
// screen is open; each finished sweep is drawn as a spectrum (a bar a point) and a new row on top of a waterfall that
// flows down. The waterfall's history is the frame buffer itself, scrolled a row a sweep (gfx_scroll_down), so it
// costs no RAM. Up / Down narrow and widen the span, 4 / 6 move it, 5 centers the strongest signal, OK listens to it
// in the VFO, Back stops the scope and gives the receiver back.
#include "config.h"
#if CONFIG_SCOPE
#include <string.h>
#include "ui_nav.h"
#include "fmt.h"
#include "i18n.h"
#include "radio/scope.h"

// Spans of 100 steps: the steps are round (1, 2.5, 5, 10, 25, 50, 100 kHz) and the points fall on the channel raster
static const uint32_t spans[] = { 100000, 250000, 500000, 1000000, 2500000, 5000000, 10000000 };
#define SPAN_DEFAULT	4	// 2.5 MHz, 25 kHz a point
#define SPAN_STEPS	100u
#define ROW_PX		2	// a sweep's row in the waterfall

static uint32_t center_hz;
static uint8_t span_i;
static uint16_t points;
static uint32_t drawn_sweeps;		// the sweep drawn last
static uint32_t drawn_strips, drawn_hints;	// the UI's draw counters after this screen's last draw
static bool drawn_valid;
static int spec_y, spec_h, info_y, wf_y, wf_h;	// the layout of the last whole draw
static int16_t floor_dbm;		// the noise floor, followed slowly: what the colors count from
static uint32_t peak_hz;
static int16_t peak_dbm;
static scope_sweep_t sw;		// static: not on the UI task's stack

static uint32_t step_hz(void)
{
	return spans[span_i] / (uint32_t)(points - 1u);	// SPAN_STEPS, or more coarsely on a panel narrower than that
}

static void request(void)
{
	uint32_t span = step_hz() * (uint32_t)(points - 1u);
	radio_req_scope(center_hz > span / 2u ? center_hz - span / 2u : 0u, step_hz(), points);
	drawn_valid = false;	// a new span: a new waterfall
}

static void scope_enter(void)
{
	points = (uint16_t)(gfx_width() > (int)SPAN_STEPS ? SPAN_STEPS + 1u : (unsigned)gfx_width());
	span_i = SPAN_DEFAULT;
	center_hz = ui_view()->ch.rx_hz != 0 ? ui_view()->ch.rx_hz : 433500000u;
	floor_dbm = 0;
	peak_hz = 0;
	request();
}

static void scope_leave(void)
{
	radio_req_scope(0, 0, 0);
}

// The waterfall's color for a level this far above the floor (dB): navy, blue, cyan, green, yellow, red
static color_t heat(int d)
{
	static const color_t c[] = { RGB565(0x00, 0x08, 0x30), RGB565(0x10, 0x30, 0xA0), RGB565(0x00, 0xA0, 0xE0),
		RGB565(0x30, 0xD0, 0x40), RGB565(0xF0, 0xE0, 0x20), RGB565(0xF0, 0x30, 0x20) };
	return c[d < 4 ? 0 : d < 8 ? 1 : d < 13 ? 2 : d < 19 ? 3 : d < 27 ? 4 : 5];
}

static int level_dbm(uint8_t v)
{
	return (int)v - SCOPE_LEVEL_OFFSET;
}

// The floor: the sweep's median (a band is mostly empty), followed with a little inertia
static void follow_floor(void)
{
	uint8_t hist[64] = { 0 };	// levels from -140 dBm in 1 dB bins
	int n = 0;
	for (uint16_t i = 0; i < sw.n; i++) {
		if (sw.level[i] == SCOPE_LEVEL_NONE)
			continue;
		int b = level_dbm(sw.level[i]) + 140;
		hist[b < 0 ? 0 : b > 63 ? 63 : b]++;
		n++;
	}
	if (n == 0)
		return;
	int want = n / 2, acc = 0, b = 0;
	while (b < 63 && acc + hist[b] <= want)
		acc += hist[b++];
	int f = b - 140;
	floor_dbm = floor_dbm == 0 ? (int16_t)f : (int16_t)((floor_dbm * 3 + f) / 4);
}

static void draw_spectrum(void)
{
	int w = gfx_width();
	gfx_fill(0, spec_y, w, spec_h, ui_col.bg);
	peak_dbm = -200;
	for (uint16_t i = 0; i < sw.n; i++) {
		if (sw.level[i] == SCOPE_LEVEL_NONE)
			continue;
		int dbm = level_dbm(sw.level[i]), d = dbm - floor_dbm;
		if (dbm > peak_dbm) {
			peak_dbm = (int16_t)dbm;
			peak_hz = (sw.lo_hz + i * sw.step_hz + 500u) / 1000u * 1000u;	// to the kHz: what OK tunes
		}
		int bh = (d + 3) * spec_h / 40;		// 40 dB over the floor fills it; the floor shows as a thin line
		bh = bh < 1 ? 1 : bh > spec_h ? spec_h : bh;
		int x0 = i * w / sw.n, x1 = (i + 1) * w / sw.n;
		gfx_fill(x0, spec_y + spec_h - bh, x1 - x0 > 0 ? x1 - x0 : 1, bh, heat(d));
	}
	// The middle: a dotted line where the span is centered
	for (int y = spec_y; y < spec_y + spec_h; y += 3)
		gfx_pixel(w / 2, y, ui_col.dim);
}

static void draw_info(void)
{
	const font_t *f = ui_layout.small;
	int w = gfx_width();
	char left[24], right[24];
	sbuf_t b;
	gfx_fill(0, info_y, w, f->h, ui_col.bg);
	sb_init(&b, left, sizeof left);
	sb_freq(&b, center_hz);
	sb_init(&b, right, sizeof right);
	if (peak_hz != 0) {
		sb_str(&b, GLYPH_UP);
		sb_freq(&b, peak_hz);
		sb_chr(&b, ' ');
		sb_i32(&b, peak_dbm);
	}
	gfx_text(f, 0, info_y, left, ui_col.fg);
	gfx_text(f, w - gfx_text_width(f, right), info_y, right, ui_col.warn);
}

static void draw_row(void)
{
	int w = gfx_width();
	gfx_scroll_down(wf_y, wf_h, ROW_PX);
	for (uint16_t i = 0; i < sw.n; i++) {
		int x0 = i * w / sw.n, x1 = (i + 1) * w / sw.n;
		color_t c = sw.level[i] == SCOPE_LEVEL_NONE ? ui_col.bg : heat(level_dbm(sw.level[i]) - floor_dbm);
		gfx_fill(x0, wf_y, x1 - x0 > 0 ? x1 - x0 : 1, ROW_PX, c);
	}
}

static const char *hint(void)
{
	if (!ui_view()->scope)
		return TR(SCOPE_HINT_STOPPED, "OK start again  Back");
	return TR(SCOPE_HINT, TEXT_ALT_OPEN "Up Dn span  4 6 move  OK listen" TEXT_ALT_NEXT "Up Dn span  OK listen"
		TEXT_ALT_CLOSE);
}

static void title(char *buf, size_t len)
{
	sbuf_t b;
	sb_init(&b, buf, len);
	uint32_t span = spans[span_i];
	sb_str(&b, GLYPH_ARROW);
	if (span >= 1000000u) {
		sb_u32(&b, span / 1000000u, 1);
		if (span % 1000000u) {
			sb_chr(&b, '.');
			sb_u32(&b, span % 1000000u / 100000u, 1);
		}
		sb_str(&b, " MHz");
	} else {
		sb_u32(&b, span / 1000u, 1);
		sb_str(&b, " kHz");
	}
}

static void scope_draw(void)
{
	char t[16];
	title(t, sizeof t);
	bool fresh = scope_copy(&sw) && sw.n == points;
	if (fresh && sw.n > 1) {
		uint32_t mid = sw.lo_hz + sw.step_hz * (uint32_t)(sw.n - 1u) / 2u;
		center_hz = mid;		// the core may have moved the span inside the band
	}
	bool keep = drawn_valid && ui_strip_draws == drawn_strips && ui_hint_draws == drawn_hints;
	if (!keep) {
		gfx_clear(ui_col.bg);
		int top = ui_draw_top(ui_view(), &ui_st, TR(SCOPE_TITLE, "Scope"), t);
		int bottom = gfx_height() - ui_layout.small->h - 2;
		int avail = bottom - top;
		spec_y = top + 1;
		spec_h = avail * 2 / 5;
		info_y = spec_y + spec_h + 1;
		wf_y = info_y + ui_layout.small->h + 1;
		wf_h = bottom - wf_y;
		drawn_sweeps = 0;
		drawn_valid = true;
	} else {
		gfx_fill(0, 0, gfx_width(), spec_y - 1, ui_col.bg);
		ui_draw_top(ui_view(), &ui_st, TR(SCOPE_TITLE, "Scope"), t);
	}
	if (!ui_view()->scope) {
		gfx_fill(0, spec_y, gfx_width(), spec_h, ui_col.bg);
		gfx_text(ui_layout.small, 0, spec_y + 2, TR(SCOPE_BODY_STOPPED, "Stopped: the radio is back on its channel"),
			 ui_col.warn);
	} else if (fresh && sw.sweeps != drawn_sweeps) {
		follow_floor();
		draw_spectrum();
		draw_info();
		draw_row();
		drawn_sweeps = sw.sweeps;
	}
	gfx_fill(0, wf_y + wf_h, gfx_width(), gfx_height() - wf_y - wf_h, ui_col.bg);
	ui_draw_bottom(&ui_st, hint());
	ui_draw_banner(&ui_st);
	drawn_strips = ui_strip_draws;
	drawn_hints = ui_hint_draws;
}

static bool scope_key(const input_event_t *ev)
{
	int zoom = 0;
	if (ev->action == ACT_ENC_STEP)
		zoom = ev->value > 0 ? 1 : ev->value < 0 ? -1 : 0;
	else if (ev->gesture != GESTURE_PRESS && ev->gesture != GESTURE_REPEAT)
		return false;
	else if (ev->action == ACT_NAV_UP || ev->action == ACT_DIGIT_3)
		zoom = 1;
	else if (ev->action == ACT_NAV_DOWN || ev->action == ACT_DIGIT_1)
		zoom = -1;
	if (!ui_view()->scope) {
		if (ev->action == ACT_SELECT && ev->gesture == GESTURE_PRESS) {
			request();
			ui_dirty();
			return true;
		}
		return zoom != 0;
	}
	if (zoom != 0) {
		int s = span_i - zoom;		// up: a narrower span
		span_i = (uint8_t)(s < 0 ? 0 : s >= (int)(sizeof spans / sizeof spans[0]) ? (int)(sizeof spans / sizeof spans[0]) - 1 : s);
		request();
		ui_dirty();
		return true;
	}
	switch (ev->action) {
	case ACT_DIGIT_4: case ACT_NAV_LEFT: center_hz -= spans[span_i] / 4u; break;
	case ACT_DIGIT_6: case ACT_NAV_RIGHT: center_hz += spans[span_i] / 4u; break;
	case ACT_DIGIT_5:
		if (peak_hz == 0)
			return true;
		center_hz = peak_hz;
		break;
#if CONFIG_VFO
	case ACT_SELECT:
		if (peak_hz == 0)
			return true;
		// Listen to the strongest signal: the scope stops, the VFO takes its frequency
		radio_req_scope(0, 0, 0);
		radio_req_vfo_set(peak_hz);
		ui_go_home();
		return true;
#endif
	default:
		return false;
	}
	request();
	ui_dirty();
	return true;
}

// The UI redraws this screen at its fast rate while the scope runs (ui_app.c): a sweep takes about half a second
bool ui_scope_busy(void)
{
	return ui_view()->scope;
}

const ui_scr_def_t ui_scope_screen = {
	.name = "scope", .flags = SF_FIELD, .key = scope_key, .draw = scope_draw, .enter = scope_enter,
	.leave = scope_leave,
};
#endif
