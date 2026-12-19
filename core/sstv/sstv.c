// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// SSTV receive (sstv.h, docs/spec/sstv.md 3-5). The audio is mixed down around 1700 Hz, low-pass filtered and turned
// into a frequency per sample (the phase step of the complex signal). A smoothed copy finds the VIS code and the
// sync pulses; the frequency itself, averaged over each pixel's span, gives the pixels. Lines are timed from the VIS
// code's end and kept in step by the sync pulses, a phase and rate loop that also takes out the slant of a sender
// whose clock differs from ours. Each mode's picture is scaled to SSTV_W x SSTV_H as it comes in.
#include "config.h"
#if CONFIG_SSTV
#include <math.h>
#include <string.h>
#include "sstv.h"

#define F_CENTER	1700.0f		// the mix-down point: the picture's band is 1500-2300 Hz, sync 1200, VIS 1100-1300
#define F_BLACK		1500.0f
#define F_WHITE		2300.0f
#define F_LEADER	1900.0f
#define F_LOW		1350.0f		// under it: sync (1200 Hz) or a VIS bit's 1100 / 1200 / 1300
#define F_VIS_SPLIT	1200.0f		// a VIS bit: 1100 Hz is 1, 1300 Hz is 0
#define LPF_HZ		1000.0f		// the complex signal's low pass: passes 700-2700 Hz, stops the mix's image
#define SMOOTH_MS	0.5f		// the smoothed frequency's time constant (VIS, sync)

#define VIS_BIT_US	30000u
#define VIS_LEADER_MIN_US	120000u	// of a leader's 300 ms: enough to tell it from a picture's mid gray
#define VIS_START_MIN_US	20000u	// the start bit's 30 ms, longer than the 10 ms break between the two leaders

// Filter delays, in samples at 8 kHz (scaled by the rate): what the frequency (PIX) and the smoothed frequency (EDGE)
// lag the audio, so pixels and pulse edges land where the sender put them. Measured with tests/host/sstvTest.c
#define PIX_DELAY_8K	3.0f
#define EDGE_DELAY_8K	6.0f

// One mode (sstv.h): its line and where each part of it lies, in microseconds from the line's start
enum { SEG_Y, SEG_Y2, SEG_R, SEG_G, SEG_B, SEG_CR, SEG_CB, SEG_CALT, SEG_NONE };
typedef struct {
	uint32_t start, len;
	uint8_t kind;
} seg_t;
typedef struct {
	const char *name;
	uint8_t vis;
	uint8_t nseg;
	uint16_t lines;		// picture lines
	uint8_t per_period;	// picture lines a period carries (PD: 2)
	uint32_t period;	// a period, us
	uint32_t sync_at, sync_len;	// the sync pulse in the period
	uint32_t first;		// before the first period (Scottie's starting sync pulse)
	seg_t seg[4];
} sstv_def_t;

// The mode specifications (public: the amateur SSTV mode tables)
#define PD(nm, v, ch, ln) { nm, v, 4, ln, 2, 22080u + 4u * (ch), 0u, 20000u, 0u, \
	{ { 22080u, ch, SEG_Y }, { 22080u + (ch), ch, SEG_CR }, { 22080u + 2u * (ch), ch, SEG_CB }, \
	  { 22080u + 3u * (ch), ch, SEG_Y2 } } }
#define MARTIN(nm, v, ch) { nm, v, 3, 256, 1, 4862u + 4u * 572u + 3u * (ch), 0u, 4862u, 0u, \
	{ { 5434u, ch, SEG_G }, { 5434u + (ch) + 572u, ch, SEG_B }, { 5434u + 2u * ((ch) + 572u), ch, SEG_R } } }
#define SCOTTIE(nm, v, ch) { nm, v, 3, 256, 1, 3u * 1500u + 9000u + 3u * (ch), 1500u + (ch) + 1500u + (ch), 9000u, \
	9000u, { { 1500u, ch, SEG_G }, { 3000u + (ch), ch, SEG_B }, { 3000u + 2u * (ch) + 10500u, ch, SEG_R } } }

static const sstv_def_t modes[SSTV_MODES] = {
	[SSTV_ROBOT36] = { "Robot 36", 8, 2, 240, 1, 150000u, 0u, 9000u, 0u,
			   { { 12000u, 88000u, SEG_Y }, { 106000u, 44000u, SEG_CALT } } },
	[SSTV_ROBOT72] = { "Robot 72", 12, 3, 240, 1, 300000u, 0u, 9000u, 0u,
			   { { 12000u, 138000u, SEG_Y }, { 156000u, 69000u, SEG_CR }, { 231000u, 69000u, SEG_CB } } },
	[SSTV_MARTIN1] = MARTIN("Martin M1", 44, 146432u),
	[SSTV_MARTIN2] = MARTIN("Martin M2", 40, 73216u),
	[SSTV_SCOTTIE1] = SCOTTIE("Scottie S1", 60, 138240u),
	[SSTV_SCOTTIE2] = SCOTTIE("Scottie S2", 56, 88064u),
	[SSTV_SCOTTIEDX] = SCOTTIE("Scottie DX", 76, 345600u),
	[SSTV_PD50] = PD("PD 50", 93, 91520u, 256),
	[SSTV_PD90] = PD("PD 90", 99, 170240u, 256),
	[SSTV_PD120] = PD("PD 120", 95, 121600u, 496),
	[SSTV_PD180] = PD("PD 180", 96, 183040u, 496),
};

const char *sstv_mode_name(uint8_t mode)
{
	return mode < SSTV_MODES ? modes[mode].name : "";
}

uint8_t sstv_mode_by_vis(uint8_t vis)
{
	for (uint8_t m = 0; m < SSTV_MODES; m++)
		if (modes[m].vis == vis)
			return m;
	return SSTV_MODES;
}

// --- the picture ---

static uint8_t luma[SSTV_H][SSTV_W * 5u / 8u];		// 5 bits a pixel, the first pixel in the low bits
static uint8_t chroma[SSTV_CH][SSTV_CW][2];		// Cb, Cr
static volatile uint8_t pic_mode = SSTV_MODES;
static volatile uint16_t pic_rows;
static volatile uint32_t pic_serial;

static void luma_put(uint16_t y, uint16_t x, uint8_t v5)
{
	uint32_t bit = (uint32_t)x * 5u;
	uint8_t *p = &luma[y][bit >> 3];
	uint16_t w = (uint16_t)(p[0] | ((bit >> 3) + 1u < sizeof luma[0] ? p[1] << 8 : 0));
	uint16_t m = (uint16_t)(0x1Fu << (bit & 7u));
	w = (uint16_t)((w & ~m) | ((uint16_t)v5 << (bit & 7u)));
	p[0] = (uint8_t)w;
	if ((bit >> 3) + 1u < sizeof luma[0])
		p[1] = (uint8_t)(w >> 8);
}

static uint8_t luma_get(uint16_t y, uint16_t x)
{
	uint32_t bit = (uint32_t)x * 5u;
	const uint8_t *p = &luma[y][bit >> 3];
	uint16_t w = (uint16_t)(p[0] | ((bit >> 3) + 1u < sizeof luma[0] ? p[1] << 8 : 0));
	return (uint8_t)((w >> (bit & 7u)) & 0x1Fu);
}

static void pic_blank(void)
{
	memset(luma, 0, sizeof luma);
	memset(chroma, 128, sizeof chroma);
	pic_rows = 0;
}

void sstv_clear(void)
{
	pic_blank();
	pic_mode = SSTV_MODES;
}

// The grid point for pixel p of n on a grid of n / 4: its center is at 4g + 1.5
static void grid_w(uint16_t p, uint16_t ng, uint16_t *g0, uint16_t *g1, uint8_t *f)
{
	int32_t q = (int32_t)p * 2 - 3;		// in half pixels from the first center
	if (q < 0)
		q = 0;
	uint32_t g = (uint32_t)q / 8u;
	*g0 = (uint16_t)(g < ng ? g : ng - 1u);
	*g1 = (uint16_t)(g + 1u < ng ? g + 1u : ng - 1u);
	*f = (uint8_t)(((uint32_t)q % 8u) * 32u);	// 0..224 of 256
}

void sstv_ycc(uint16_t x, uint16_t y, uint8_t *yy, uint8_t *cb, uint8_t *cr)
{
	if (x >= SSTV_W || y >= SSTV_H) {
		*yy = 0;
		*cb = *cr = 128;
		return;
	}
	uint8_t l = luma_get(y, x);
	*yy = (uint8_t)((l << 3) | (l >> 2));
	uint16_t x0, x1, y0, y1;
	uint8_t fx, fy;
	grid_w(x, SSTV_CW, &x0, &x1, &fx);
	grid_w(y, SSTV_CH, &y0, &y1, &fy);
	for (int c = 0; c < 2; c++) {
		uint32_t a = chroma[y0][x0][c] * (256u - fx) + chroma[y0][x1][c] * fx;
		uint32_t b = chroma[y1][x0][c] * (256u - fx) + chroma[y1][x1][c] * fx;
		uint8_t v = (uint8_t)((a * (256u - fy) + b * fy + 32768u) >> 16);
		if (c == 0)
			*cb = v;
		else
			*cr = v;
	}
}

static uint8_t clamp8(int32_t v)
{
	return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}

// JFIF's YCbCr, full range (ITU-T T.871), in 1/1024
void sstv_rgb(uint16_t x, uint16_t y, uint8_t *r, uint8_t *g, uint8_t *b)
{
	uint8_t yy, cb, cr;
	sstv_ycc(x, y, &yy, &cb, &cr);
	int32_t Y = (int32_t)yy * 1024, u = (int32_t)cb - 128, v = (int32_t)cr - 128;
	*r = clamp8((Y + 1436 * v + 512) >> 10);
	*g = clamp8((Y - 352 * u - 731 * v + 512) >> 10);
	*b = clamp8((Y + 1815 * u + 512) >> 10);
}

static void rgb_to_ycc(uint8_t r, uint8_t g, uint8_t b, uint8_t *yy, uint8_t *cb, uint8_t *cr)
{
	int32_t Y = 306 * r + 601 * g + 117 * b;
	*yy = clamp8((Y + 512) >> 10);
	*cb = clamp8(((-173 * r - 339 * g + 512 * b + 512) >> 10) + 128);
	*cr = clamp8(((512 * r - 429 * g - 83 * b + 512) >> 10) + 128);
}

// --- the decoder ---

enum { V_LEADER, V_START, V_BITS };

static struct {
	uint32_t rate;
	float us;			// samples a microsecond
	// mix, filter, discriminator
	float nco_c, nco_s, rot_c, rot_s;
	float b0[2], b1[2], b2[2], a1[2], a2[2];
	float zi[2][2], zq[2][2];	// the two biquads' state (direct form II transposed), I and Q
	float pi, pq;
	float fsm, a_sm;		// smoothed frequency, its coefficient
	float pix_delay, edge_delay;
	uint32_t n;			// samples since the start
	uint32_t nco_n;
	// VIS
	uint8_t vstate;
	uint32_t lead_run, lead_miss, low_run, t_cand;
	float t_start;
	float vsum[10];
	uint16_t vcnt[10];
	// the picture coming in
	uint8_t state, mode;
	float n0;			// the first period's start (sample)
	float T0, P, P_nom;		// the period loop: phase (samples from n0) and length
	int32_t cur_k;
	uint32_t periods;
	float seg0[4], seg1[4];		// a period's parts, in samples
	float sync_at, sync_len;
	int8_t seg;			// the part being summed (-1: none)
	uint16_t acc[SSTV_W];
	uint8_t cnt[SSTV_W];
	uint8_t line[4][SSTV_W];	// the period's parts by slot (sstv.c slot_of)
	uint8_t have;			// slots filled this period
	uint8_t row[3][SSTV_W];		// Y Cb Cr of the output row being averaged
	int16_t row_y;
	uint8_t row_n;
	uint32_t sync_low;		// smoothed frequency under F_LOW: a sync pulse's samples so far
	uint32_t vis_bad;
	uint32_t fed, gap;
	uint16_t peak;
	uint32_t lead_max;
	bool listen;
} d;

void sstv_listen(bool on)
{
	d.listen = on;
}

bool sstv_listening(void)
{
	return d.listen;
}

// Butterworth biquad (bilinear transform, prewarped)
static void lpf_design(int i, float fc, float q)
{
	float k = tanf(3.14159265f * fc / (float)d.rate), n = 1.0f / (1.0f + k / q + k * k);
	d.b0[i] = k * k * n;
	d.b1[i] = 2.0f * d.b0[i];
	d.b2[i] = d.b0[i];
	d.a1[i] = 2.0f * (k * k - 1.0f) * n;
	d.a2[i] = (1.0f - k / q + k * k) * n;
}

static float biquad(int i, float *z, float x)
{
	float y = d.b0[i] * x + z[0];
	z[0] = d.b1[i] * x - d.a1[i] * y + z[1];
	z[1] = d.b2[i] * x - d.a2[i] * y;
	return y;
}

// atan2 to about 1e-5 rad (a polynomial on [0, 1] and the octant)
static float fast_atan2(float y, float x)
{
	float ax = fabsf(x), ay = fabsf(y), mx = ax > ay ? ax : ay, mn = ax > ay ? ay : ax;
	if (mx <= 0.0f)
		return 0.0f;
	float a = mn / mx, s = a * a;
	float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
	if (ay > ax)
		r = 1.57079637f - r;
	if (x < 0.0f)
		r = 3.14159274f - r;
	return y < 0.0f ? -r : r;
}

void sstv_rx_start(uint32_t rate_hz)
{
	bool listen = d.listen;
	uint32_t bad = d.vis_bad;
	memset(&d, 0, sizeof d);	// the counters too: they count from the screen's opening
	d.listen = listen;
	d.vis_bad = bad;
	d.rate = rate_hz < 8000u ? 8000u : rate_hz;
	d.us = (float)d.rate / 1e6f;
	float w = 2.0f * 3.14159265f * F_CENTER / (float)d.rate;
	d.rot_c = cosf(w);
	d.rot_s = sinf(w);
	d.nco_c = 1.0f;
	lpf_design(0, LPF_HZ, 0.5411961f);
	lpf_design(1, LPF_HZ, 1.3065630f);
	d.a_sm = 1.0f - expf(-1.0f / (SMOOTH_MS * 1e-3f * (float)d.rate));
	d.fsm = F_CENTER;
	d.pix_delay = PIX_DELAY_8K * (float)d.rate / 8000.0f;
	d.edge_delay = EDGE_DELAY_8K * (float)d.rate / 8000.0f;
	d.state = pic_mode < SSTV_MODES && pic_rows > 0 ? SSTV_DONE : SSTV_IDLE;
	d.mode = SSTV_MODES;
	d.seg = -1;
	d.row_y = -1;
}

void sstv_status(sstv_status_t *out)
{
	out->state = d.state;
	out->mode = pic_mode;
	out->rows = pic_rows;
	out->serial = pic_serial;
	out->vis_bad = d.vis_bad;
	out->slant_ppm = d.P_nom > 0.0f ? (int16_t)((d.P / d.P_nom - 1.0f) * 1e6f) : 0;
	out->fed = d.fed;
	out->gap = d.gap;
	out->peak = d.peak;
	out->freq_hz = d.rate ? (uint16_t)(d.fsm < 0.0f ? 0.0f : d.fsm > 9999.0f ? 9999.0f : d.fsm) : 0u;
	out->lead_max_ms = d.rate ? (uint16_t)((float)d.lead_max / d.us / 1000.0f) : 0u;
}

// --- rows out ---

static void row_flush(void)
{
	if (d.row_y < 0 || d.row_n == 0)
		return;
	uint16_t y = (uint16_t)d.row_y;
	for (uint16_t x = 0; x < SSTV_W; x++)
		luma_put(y, x, (uint8_t)((d.row[0][x] * 31u + 127u) / 255u));
	uint16_t cy = y / 4u, sub = y % 4u;
	for (uint16_t bx = 0; bx < SSTV_CW; bx++) {
		for (int c = 0; c < 2; c++) {
			const uint8_t *p = &d.row[1 + c][bx * 4u];
			uint32_t v = (p[0] + p[1] + p[2] + p[3] + 2u) / 4u;
			uint8_t *s = &chroma[cy][bx][c];
			*s = sub == 0 ? (uint8_t)v : (uint8_t)((*s * sub + v + sub / 2u) / (sub + 1u));
		}
	}
	pic_rows = (uint16_t)(y + 1u);
	d.row_n = 0;
}

// A picture line, as Y Cb Cr: averaged into the output row it falls in
static void row_put(uint32_t line, const uint8_t *yy, const uint8_t *cb, const uint8_t *cr)
{
	const sstv_def_t *m = &modes[d.mode];
	int16_t y = (int16_t)(line * SSTV_H / m->lines);
	if (y >= (int16_t)SSTV_H)
		return;
	if (y != d.row_y) {
		row_flush();
		d.row_y = y;
		d.row_n = 0;
	}
	uint8_t n = d.row_n;
	for (uint16_t x = 0; x < SSTV_W; x++) {
		const uint8_t v[3] = { yy[x], cb[x], cr[x] };
		for (int c = 0; c < 3; c++)
			d.row[c][x] = n == 0 ? v[c] : (uint8_t)((d.row[c][x] * n + v[c] + n / 2u) / (n + 1u));
	}
	d.row_n = (uint8_t)(n < 250u ? n + 1u : n);
}

// The slot a part's pixels go to: RGB modes G 0, B 1, R 2; YCbCr modes Y 0, the second Y 1, Cr 2, Cb 3
static int slot_of(uint8_t kind, int32_t k)
{
	switch (kind) {
	case SEG_Y: case SEG_G: return 0;
	case SEG_Y2: case SEG_B: return 1;
	case SEG_CR: case SEG_R: return 2;
	case SEG_CB: return 3;
	case SEG_CALT: return (k & 1) ? 3 : 2;	// Robot 36: R-Y on even lines, B-Y on odd ones
	default: return -1;
	}
}

static void seg_finish(void)
{
	if (d.seg < 0)
		return;
	int s = slot_of(modes[d.mode].seg[d.seg].kind, d.cur_k);
	if (s >= 0) {
		for (uint16_t x = 0; x < SSTV_W; x++)
			if (d.cnt[x])
				d.line[s][x] = (uint8_t)((d.acc[x] + d.cnt[x] / 2u) / d.cnt[x]);
		d.have |= (uint8_t)(1u << s);
	}
	memset(d.acc, 0, sizeof d.acc);
	memset(d.cnt, 0, sizeof d.cnt);
	d.seg = -1;
}

static void period_finish(int32_t k)
{
	const sstv_def_t *m = &modes[d.mode];
	if (k < 0 || d.have == 0)
		return;
	if (m->seg[0].kind == SEG_G) {			// Martin, Scottie: R G B
		uint8_t yy[SSTV_W], cb[SSTV_W], cr[SSTV_W];
		for (uint16_t x = 0; x < SSTV_W; x++)
			rgb_to_ycc(d.line[2][x], d.line[0][x], d.line[1][x], &yy[x], &cb[x], &cr[x]);
		row_put((uint32_t)k, yy, cb, cr);
	} else if (d.mode == SSTV_ROBOT36) {
		if ((k & 1) == 0) {
			memcpy(d.line[1], d.line[0], SSTV_W);	// this line's Y waits for the next line's B-Y
		} else {
			row_put((uint32_t)k - 1u, d.line[1], d.line[3], d.line[2]);
			row_put((uint32_t)k, d.line[0], d.line[3], d.line[2]);
		}
	} else if (m->per_period == 2) {		// PD: two lines, one color difference
		row_put((uint32_t)k * 2u, d.line[0], d.line[3], d.line[2]);
		row_put((uint32_t)k * 2u + 1u, d.line[1], d.line[3], d.line[2]);
	} else {
		row_put((uint32_t)k, d.line[0], d.line[3], d.line[2]);
	}
	d.have = 0;
}

static void picture_end(void)
{
	seg_finish();
	period_finish(d.cur_k);
	row_flush();
	d.state = SSTV_DONE;
}

static void picture_begin(uint8_t mode, float start)
{
	const sstv_def_t *m = &modes[mode];
	d.mode = mode;
	d.state = SSTV_RX;
	d.n0 = start;
	d.P_nom = d.P = (float)m->period * d.us;
	d.T0 = (float)m->first * d.us;
	d.cur_k = -1;
	d.periods = (uint32_t)m->lines / m->per_period;
	for (uint8_t i = 0; i < m->nseg; i++) {
		d.seg0[i] = (float)m->seg[i].start * d.us;
		d.seg1[i] = (float)(m->seg[i].start + m->seg[i].len) * d.us;
	}
	d.sync_at = (float)m->sync_at * d.us;
	d.sync_len = (float)m->sync_len * d.us;
	d.seg = -1;
	d.have = 0;
	d.row_y = -1;
	d.row_n = 0;
	d.sync_low = 0;
	memset(d.acc, 0, sizeof d.acc);
	memset(d.cnt, 0, sizeof d.cnt);
	memset(d.line, 0, sizeof d.line);
	memset(d.line[2], 128, SSTV_W);
	memset(d.line[3], 128, SSTV_W);
	pic_blank();
	pic_mode = mode;
	pic_serial++;
}

// A sync pulse ended at sample e (its rising edge, the filter's lag taken out): the period loop's phase and rate
static void sync_seen(float e, float len)
{
	float lt = e - d.n0 - d.T0 - d.sync_at - d.sync_len;	// from where the pulse of period 0 would end
	float kf = lt / d.P;
	int32_t k = (int32_t)floorf(kf + 0.5f);
	if (k < 0 || (uint32_t)k >= d.periods)
		return;
	float err = lt - (float)k * d.P;
	float win = d.sync_len > 0.02f * d.P ? d.sync_len : 0.02f * d.P;
	if (fabsf(err) > win || len < 0.6f * d.sync_len)
		return;
	d.T0 += 0.4f * err;
	d.P += 0.4f * err / (float)(k + 4);		// the rate: a steady error over many periods is a clock offset
	float lim = 0.004f * d.P_nom;			// 4000 ppm at most
	if (d.P > d.P_nom + lim)
		d.P = d.P_nom + lim;
	if (d.P < d.P_nom - lim)
		d.P = d.P_nom - lim;
}

static void picture_sample(float f)
{
	float t = (float)d.n - d.pix_delay - d.n0 - d.T0;
	if (t < 0.0f)
		return;
	int32_t k = (int32_t)(t / d.P);
	if (k > d.cur_k) {
		seg_finish();
		period_finish(d.cur_k);
		d.cur_k = k;
		if ((uint32_t)k >= d.periods) {
			picture_end();
			return;
		}
	} else if (k < d.cur_k) {
		return;		// the loop moved the line's start a little later: this sample was counted already
	}
	const sstv_def_t *m = &modes[d.mode];
	float pos = t - (float)k * d.P;
	int8_t s = -1;
	for (uint8_t i = 0; i < m->nseg; i++)
		if (pos >= d.seg0[i] && pos < d.seg1[i]) {
			s = (int8_t)i;
			break;
		}
	if (s != d.seg) {
		seg_finish();
		d.seg = s;
	}
	if (s < 0)
		return;
	uint32_t x = (uint32_t)((pos - d.seg0[s]) * (float)SSTV_W / (d.seg1[s] - d.seg0[s]));
	if (x >= SSTV_W)
		x = SSTV_W - 1u;
	float v = (f - F_BLACK) * (255.0f / (F_WHITE - F_BLACK));
	uint8_t p = (uint8_t)(v < 0.0f ? 0.0f : v > 255.0f ? 255.0f : v + 0.5f);
	if (d.cnt[x] < 255u) {
		d.acc[x] = (uint16_t)(d.acc[x] + p);
		d.cnt[x]++;
	}
}

static void vis_sample(float fs)
{
	float n = (float)d.n - d.edge_delay;
	switch (d.vstate) {
	case V_LEADER:
		if (fabsf(fs - F_LEADER) < 120.0f) {
			d.lead_run++;
			d.lead_miss = 0;
			if (d.lead_run > d.lead_max)
				d.lead_max = d.lead_run;
		} else if (fs < F_LOW && (float)d.lead_run >= VIS_LEADER_MIN_US * d.us) {
			d.vstate = V_START;
			d.low_run = 1;
			d.t_cand = d.n;
		} else if ((float)++d.lead_miss > 3000.0f * d.us) {
			d.lead_run = 0;		// not the glide from one tone to the next: something else
		}
		break;
	case V_START:
		if (fs < F_LOW) {
			if ((float)++d.low_run >= VIS_START_MIN_US * d.us) {
				d.vstate = V_BITS;
				d.t_start = (float)d.t_cand - d.edge_delay;
				memset(d.vsum, 0, sizeof d.vsum);
				memset(d.vcnt, 0, sizeof d.vcnt);
			}
		} else {		// the break between the leaders: the second leader follows
			d.vstate = V_LEADER;
			d.lead_run = fabsf(fs - F_LEADER) < 120.0f ? 1u : 0u;
		}
		break;
	case V_BITS: {
		// Bit i (0..6 the code LSB first, 7 even parity, 8 the stop bit) is 30 ms from (i + 1) x 30 ms after the start
		// bit's start; its middle 60 % is summed
		float t = (n - d.t_start) / d.us;
		int32_t i = (int32_t)(t / (float)VIS_BIT_US) - 1;
		float in = t - (float)(i + 1) * (float)VIS_BIT_US;
		if (i >= 0 && i < 9 && in >= 0.2f * VIS_BIT_US && in < 0.8f * VIS_BIT_US) {
			d.vsum[i] += fs;
			d.vcnt[i]++;
		}
		if (i >= 9) {
			uint8_t code = 0, ones = 0;
			bool ok = d.vcnt[8] > 0 && d.vsum[8] / d.vcnt[8] < F_LOW;
			for (int b = 0; b < 8 && ok; b++) {
				if (d.vcnt[b] == 0) {
					ok = false;
					break;
				}
				float f = d.vsum[b] / d.vcnt[b];
				if (f > F_LOW + 100.0f)
					ok = false;
				bool one = f < F_VIS_SPLIT;
				ones = (uint8_t)(ones + one);
				if (one && b < 7)
					code |= (uint8_t)(1u << b);
			}
			uint8_t mode = ok && (ones & 1u) == 0 ? sstv_mode_by_vis(code) : SSTV_MODES;
			if (mode < SSTV_MODES)
				picture_begin(mode, d.t_start + 300000.0f * d.us);
			else
				d.vis_bad++;
			d.vstate = V_LEADER;
			d.lead_run = 0;
		}
		break;
	}
	}
}

static void sync_sample(float fs)
{
	if (fs < F_LOW) {
		d.sync_low++;
		return;
	}
	if (d.sync_low > 0) {
		float len = (float)d.sync_low;
		if (len >= 0.6f * d.sync_len && len <= 2.0f * d.sync_len)
			sync_seen((float)d.n - d.edge_delay, len);
		d.sync_low = 0;
	}
}

void sstv_rx_feed(const int16_t *pcm, uint32_t n)
{
	if (d.rate == 0)
		return;
	d.fed += n;
	for (uint32_t i = 0; i < n; i++) {
		int16_t a = pcm[i] < 0 ? (int16_t)(pcm[i] == INT16_MIN ? INT16_MAX : -pcm[i]) : pcm[i];
		if ((uint16_t)a > d.peak)
			d.peak = (uint16_t)a;
		float x = (float)pcm[i] * (1.0f / 32768.0f);
		float vi = biquad(1, d.zi[1], biquad(0, d.zi[0], x * d.nco_c));
		float vq = biquad(1, d.zq[1], biquad(0, d.zq[0], -x * d.nco_s));
		float c = d.nco_c * d.rot_c - d.nco_s * d.rot_s;
		d.nco_s = d.nco_s * d.rot_c + d.nco_c * d.rot_s;
		d.nco_c = c;
		if (++d.nco_n >= 1024u) {			// keep the oscillator on the unit circle
			float g = 1.0f / sqrtf(d.nco_c * d.nco_c + d.nco_s * d.nco_s);
			d.nco_c *= g;
			d.nco_s *= g;
			d.nco_n = 0;
		}
		float re = vi * d.pi + vq * d.pq, im = vq * d.pi - vi * d.pq;
		d.pi = vi;
		d.pq = vq;
		float f = F_CENTER + fast_atan2(im, re) * ((float)d.rate / (2.0f * 3.14159265f));
		d.fsm += (f - d.fsm) * d.a_sm;
		d.n++;
		if (d.state == SSTV_RX) {
			sync_sample(d.fsm);
			picture_sample(f);
		} else {
			vis_sample(d.fsm);
		}
	}
}

void sstv_rx_gap(uint32_t samples)
{
	if (d.rate == 0 || samples == 0)
		return;
	d.gap += samples;
	// Nothing heard: no pixels, no pulses; the picture's clock runs on, and a VIS code in progress is lost
	if (d.state == SSTV_RX) {
		d.n += samples;
		float t = (float)d.n - d.pix_delay - d.n0 - d.T0;
		if (t >= 0.0f && (uint32_t)(t / d.P) >= d.periods)
			picture_end();
	} else {
		d.n += samples;
		d.vstate = V_LEADER;
		d.lead_run = 0;
	}
	d.sync_low = 0;
}

#endif
