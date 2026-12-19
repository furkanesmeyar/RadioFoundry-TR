// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// Tools > SSTV (docs/spec/sstv.md 6): while this screen is open the radio feeds FM receive audio to the SSTV decoder
// (core/sstv/sstv.c), and the picture coming in, or the last one, fills the screen. On a 16-color panel each draw
// picks the picture's own palette (k-means on a quarter of its pixels, SSTV_COLORS colors beside the background and
// the text) and spreads each pixel's error to its neighbors (Floyd-Steinberg), so photos keep their colors and
// gradients. A full-color panel draws the picture as it is, a one-bit panel dithers its luma. 0 clears the picture,
// Back leaves and gives the audio back to APRS.
#include "config.h"
#if CONFIG_SSTV
#include <string.h>
#include "ui_nav.h"
#include "fmt.h"
#include "i18n.h"
#include "sstv/sstv.h"
#if CONFIG_SATELLITE_TLE
#include "ui_svc.h"
#include "satellite/tracking.h"
#endif

#define SSTV_COLORS	14		// of the panel's 16: the background and the text's white take the other two
#define SAMPLE_STEP	2		// k-means on every second pixel each way
#define KMEANS_ROUNDS	3

static uint32_t drawn_sig;
static bool drawn_valid;
static uint32_t drawn_strips, drawn_hints;
static uint8_t pal[SSTV_COLORS][3];
static uint8_t pal_n;
static int8_t err_row[3][SSTV_W + 2];	// Floyd-Steinberg: the next row's errors, R G B, in levels (RAM is short)
static uint32_t sum[SSTV_COLORS][4];	// k-means: R G B and count a color (static: not on the UI task's stack)

bool ui_sstv_busy(void)
{
	sstv_status_t st;
	sstv_status(&st);
	return st.state == SSTV_RX;
}

static void sstv_enter(void)
{
	drawn_valid = false;
	sstv_listen(true);
}

static void sstv_leave(void)
{
	sstv_listen(false);
}

static bool sstv_key(const input_event_t *ev)
{
	if (ev->gesture == GESTURE_PRESS && ev->action == ACT_DIGIT_0) {
		sstv_clear();
		ui_toast(TR(SSTV_TOAST_CLEARED, "Picture cleared"));
		ui_dirty();
		return true;
	}
	return false;
}

// --- the palette: k-means from the farthest points ---

static uint32_t dist(const uint8_t *a, uint8_t r, uint8_t g, uint8_t b)
{
	int32_t dr = (int32_t)a[0] - r, dg = (int32_t)a[1] - g, db = (int32_t)a[2] - b;
	return (uint32_t)(2 * dr * dr + 4 * dg * dg + db * db);	// the eye: green counts most, blue least
}

static uint8_t nearest(uint8_t r, uint8_t g, uint8_t b)
{
	uint8_t best = 0;
	uint32_t bd = UINT32_MAX;
	for (uint8_t i = 0; i < pal_n; i++) {
		uint32_t dd = dist(pal[i], r, g, b);
		if (dd < bd) {
			bd = dd;
			best = i;
		}
	}
	return best;
}

static void palette_pick(uint16_t rows)
{
	uint8_t r, g, b;
	// The first color: the picture's mean; each next one the sample farthest from those so far
	memset(sum, 0, sizeof sum);
	for (uint16_t y = 0; y < rows; y += SAMPLE_STEP)
		for (uint16_t x = 0; x < SSTV_W; x += SAMPLE_STEP) {
			sstv_rgb(x, y, &r, &g, &b);
			sum[0][0] += r;
			sum[0][1] += g;
			sum[0][2] += b;
			sum[0][3]++;
		}
	if (sum[0][3] == 0) {
		pal_n = 0;
		return;
	}
	for (int c = 0; c < 3; c++)
		pal[0][c] = (uint8_t)(sum[0][c] / sum[0][3]);
	pal_n = 1;
	while (pal_n < SSTV_COLORS) {
		uint32_t far = 0;
		uint8_t fr = 0, fg = 0, fb = 0;
		for (uint16_t y = 0; y < rows; y += SAMPLE_STEP)
			for (uint16_t x = 0; x < SSTV_W; x += SAMPLE_STEP) {
				sstv_rgb(x, y, &r, &g, &b);
				uint32_t dd = dist(pal[nearest(r, g, b)], r, g, b);
				if (dd > far) {
					far = dd;
					fr = r;
					fg = g;
					fb = b;
				}
			}
		if (far == 0)
			break;		// fewer colors in the picture than the palette holds
		pal[pal_n][0] = fr;
		pal[pal_n][1] = fg;
		pal[pal_n][2] = fb;
		pal_n++;
	}
	for (int round = 0; round < KMEANS_ROUNDS; round++) {
		memset(sum, 0, sizeof sum);
		for (uint16_t y = 0; y < rows; y += SAMPLE_STEP)
			for (uint16_t x = 0; x < SSTV_W; x += SAMPLE_STEP) {
				sstv_rgb(x, y, &r, &g, &b);
				uint32_t *s = sum[nearest(r, g, b)];
				s[0] += r;
				s[1] += g;
				s[2] += b;
				s[3]++;
			}
		for (uint8_t i = 0; i < pal_n; i++)
			if (sum[i][3])
				for (int c = 0; c < 3; c++)
					pal[i][c] = (uint8_t)((sum[i][c] + sum[i][3] / 2u) / sum[i][3]);
	}
}

static uint8_t clamp8(int32_t v)
{
	return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

// Source pixel (x, y) to a block of the screen
static void put_block(int x0, int y0, uint16_t x, uint16_t y, int sw, int sh, color_t c)
{
	int ax = x0 + (int)x * sw / (int)SSTV_W, bx = x0 + ((int)x + 1) * sw / (int)SSTV_W;
	int ay = y0 + (int)y * sh / (int)SSTV_H, by = y0 + ((int)y + 1) * sh / (int)SSTV_H;
	if (bx > ax && by > ay)
		gfx_fill(ax, ay, bx - ax, by - ay, c);
}

// The picture's rows [0, rows) into the screen rectangle x0, y0, sw x sh
static void picture_draw(int x0, int y0, int sw, int sh, uint16_t rows)
{
	int bpp = gfx_bpp();
	if (bpp == 16) {
		for (uint16_t y = 0; y < rows; y++)
			for (uint16_t x = 0; x < SSTV_W; x++) {
				uint8_t r, g, b;
				sstv_rgb(x, y, &r, &g, &b);
				put_block(x0, y0, x, y, sw, sh, RGB565(r, g, b));
			}
		return;
	}
	if (bpp == 1) {
		pal_n = 2;
		memset(pal[0], 0, 3);
		memset(pal[1], 255, 3);
	} else {
		palette_pick(rows);
		if (pal_n == 0)
			return;
	}
	// One row of errors serves both rows: index x + 1 holds this row's error at x until x is read, then the next
	// row's at x - 1 (7/16 right, 3/16 below left, 5/16 below, 1/16 below right; the row below in whole levels)
	memset(err_row, 0, sizeof err_row);
	for (uint16_t y = 0; y < rows; y++) {
		int32_t carry[3] = { 0, 0, 0 }, nx_m1[3] = { 0, 0, 0 }, nx_0[3] = { 0, 0, 0 };
		for (uint16_t x = 0; x < SSTV_W; x++) {
			uint8_t rgb[3];
			sstv_rgb(x, y, &rgb[0], &rgb[1], &rgb[2]);
			if (bpp == 1)
				rgb[0] = rgb[1] = rgb[2] = (uint8_t)((rgb[0] * 77u + rgb[1] * 150u + rgb[2] * 29u) >> 8);
			uint8_t want[3];
			for (int c = 0; c < 3; c++)
				want[c] = clamp8((int32_t)rgb[c] + carry[c] / 16 + err_row[c][x + 1]);
			uint8_t i = nearest(want[0], want[1], want[2]);
			put_block(x0, y0, x, y, sw, sh, bpp == 1 ? (color_t)(i ? 0 : 1) :	// one bit: ink is dark
				  RGB565(pal[i][0], pal[i][1], pal[i][2]));
			for (int c = 0; c < 3; c++) {
				int32_t e = (int32_t)want[c] - pal[i][c];
				carry[c] = 7 * e;
				int32_t below = (nx_m1[c] + 3 * e) / 16;
				err_row[c][x] = (int8_t)(below > 127 ? 127 : below < -127 ? -127 : below);
				nx_m1[c] = nx_0[c] + 5 * e;
				nx_0[c] = e;
			}
		}
		for (int c = 0; c < 3; c++)
			err_row[c][SSTV_W] = (int8_t)(nx_m1[c] / 16 > 127 ? 127 : nx_m1[c] / 16 < -127 ? -127 : nx_m1[c] / 16);
	}
}

// Text with a dark outline, readable on any picture
static void outlined(const font_t *f, int x, int y, const char *s)
{
	for (int dy = -1; dy <= 1; dy++)
		for (int dx = -1; dx <= 1; dx++)
			if (dx || dy)
				gfx_text(f, x + dx, y + dy, s, RGB565(0, 0, 0));
	gfx_text(f, x, y, s, RGB565(0xFF, 0xFF, 0xFF));
}

// Satellite tracking under this screen (opened with 5 from a satellite's page, docs/spec/sstv.md 2.1): the satellite
// and the downlink's Doppler correction ("ISS -2.4 kHz"), or why there is none. False: not tracking
static bool doppler_text(char *out, size_t len, int32_t *off_100hz)
{
#if CONFIG_SATELLITE_TLE
	radio_satellite_view_t sv = {0};
	if (!ui_svc_satellite_view(&sv) || !sv.tracking.tracking)
		return false;
	satellite_record_brief_t brief;
	sbuf_t b;
	sb_init(&b, out, len);
	sb_str(&b, ui_svc_satellite_summary(sv.tracking.index, &brief) ? brief.name : "SAT");
	sb_str(&b, " ");
	if (sv.tracking.status == SATELLITE_TRACKING_VISIBLE) {
		int64_t hz = sv.tracking.rx_offset_hz;
		int32_t h = (int32_t)((hz >= 0 ? hz + 50 : hz - 50) / 100);	// 0.1 kHz
		*off_100hz = h;
		sb_str(&b, h < 0 ? "-" : "+");
		h = h < 0 ? -h : h;
		sb_u32(&b, (uint32_t)h / 10u, 1);
		sb_str(&b, ".");
		sb_u32(&b, (uint32_t)h % 10u, 1);
		sb_str(&b, " kHz");
	} else {
		sb_str(&b, sv.tracking.status == SATELLITE_TRACKING_BELOW_HORIZON ? TR(BELOW_HORIZON_2, "Below horizon") :
		       TR(SATELLITE_UNAVAILABLE_4, "Satellite unavailable"));
		*off_100hz = -100000 - (int32_t)sv.tracking.status;
	}
	return true;
#else
	(void)out;
	(void)len;
	(void)off_100hz;
	return false;
#endif
}

static uint32_t mix(uint32_t h, uint32_t v)
{
	return (h ^ v) * 16777619u;
}

static void sstv_draw(void)
{
	sstv_status_t st;
	sstv_status(&st);
	const radio_view_t *v = ui_view();
	if (st.mode >= SSTV_MODES) {
		drawn_valid = false;
		gfx_clear(ui_col.bg);
		int y = ui_draw_top(v, &ui_st, TR(SSTV_TITLE, "SSTV"), NULL) + 4;
		const font_t *f = ui_layout.small;
		bool fm = v->ch.mode == RADIO_MODE_FM;
		gfx_text(f, 0, y, fm ? TR(SSTV_BODY_WAITING, "Waiting for a picture") :
			 TR(SSTV_BODY_NEEDS_FM, "Select an FM channel"), fm ? ui_col.fg : ui_col.warn);
		y += f->h + 2;
		gfx_text(f, 0, y, TR(SSTV_BODY_MODES, "Robot, Martin, Scottie, PD"), ui_col.dim);
		char dop[40];
		int32_t off;
		if (doppler_text(dop, sizeof dop, &off)) {
			y += f->h + 2;
			gfx_text(f, 0, y, dop, ui_col.rx);
		}
		ui_draw_bottom(&ui_st, TR(HINT_BACK, "Back"));
		ui_draw_banner(&ui_st);
		return;
	}
	// The picture fills a landscape screen (SSTV pictures are 4:3 or 5:4, near enough to stretch); on any other the
	// largest 4:3 that fits, centered
	int W = gfx_width(), H = gfx_height();
	int sw = W, sh = H;
	if (W * 10 < H * 11 || W * 10 > H * 16) {
		sh = W * (int)SSTV_H / (int)SSTV_W;
		if (sh > H) {
			sh = H;
			sw = H * (int)SSTV_W / (int)SSTV_H;
		}
	}
	int x0 = (W - sw) / 2, y0 = (H - sh) / 2;
	char dop[40];
	int32_t off = 0;
	bool tracking = doppler_text(dop, sizeof dop, &off);
	uint32_t sig = 2166136261u;
	sig = mix(sig, tracking ? (uint32_t)off : 0x7FFFFFFFu);
	sig = mix(sig, st.serial);
	sig = mix(sig, st.rows);
	sig = mix(sig, st.state);
	sig = mix(sig, (uint32_t)(uintptr_t)ui_st.toast);
	sig = mix(sig, ui_st.banner.kind);
	sig = mix(sig, (uint32_t)ui_st.volbar);
	sig = mix(sig, (uint32_t)W << 16 | (uint32_t)H);
	if (drawn_valid && sig == drawn_sig && ui_strip_draws == drawn_strips && ui_hint_draws == drawn_hints)
		return;		// nothing new: the picture is still on the screen
	gfx_clear(RGB565(0, 0, 0));
	picture_draw(x0, y0, sw, sh, st.rows);
	char label[32];
	sbuf_t b;
	sb_init(&b, label, sizeof label);
	sb_str(&b, sstv_mode_name(st.mode));
	if (st.state == SSTV_RX) {
		sb_str(&b, " ");
		sb_u32(&b, (uint32_t)st.rows * 100u / SSTV_H, 1);
		sb_str(&b, "%");
	}
	outlined(ui_layout.tiny, x0 + 2, y0 + 2, label);
	if (tracking)
		outlined(ui_layout.tiny, x0 + 2, y0 + 4 + ui_layout.tiny->h, dop);
	ui_draw_banner(&ui_st);
	drawn_sig = sig;
	drawn_valid = true;
	drawn_strips = ui_strip_draws;
	drawn_hints = ui_hint_draws;
}

const ui_scr_def_t ui_sstv_screen = {
	.name = "sstv", .flags = SF_FIELD, .key = sstv_key, .draw = sstv_draw, .enter = sstv_enter, .leave = sstv_leave,
};

#endif
