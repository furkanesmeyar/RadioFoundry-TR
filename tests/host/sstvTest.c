// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// SSTV receive (core/sstv/sstv.c, docs/spec/sstv.md): each mode's audio, made here from a test card, decoded and
// compared with the card; a noisy one, a sender whose clock runs fast (slant), a gap in the audio, a bad VIS code.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sstv/sstv.h"
#include "debuglink/debuglink.h"
#include "debuglink/debuglink_proto.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

// --- the test card: color bars over a gray ramp over a color ramp ---

static void card(double u, double v, double *r, double *g, double *b)
{
	if (v < 1.0 / 3.0) {
		static const double bars[8][3] = { { 1, 1, 1 }, { 1, 1, 0 }, { 0, 1, 1 }, { 0, 1, 0 }, { 1, 0, 1 },
						   { 1, 0, 0 }, { 0, 0, 1 }, { 0, 0, 0 } };
		int i = (int)(u * 8.0);
		i = i > 7 ? 7 : i;
		*r = bars[i][0] * 0.9 + 0.05;
		*g = bars[i][1] * 0.9 + 0.05;
		*b = bars[i][2] * 0.9 + 0.05;
	} else if (v < 2.0 / 3.0) {
		*r = *g = *b = u;
	} else {
		*r = u;
		*g = 1.0 - u;
		*b = (v - 2.0 / 3.0) * 3.0;
	}
}

// --- the sender ---

typedef struct {
	int16_t *s;
	size_t n, cap;
	double rate;		// the sender's sample rate as our clock sees it
	double t_us;		// time sent so far
	double phase;
	double noise;		// noise amplitude (of 1.0 full scale)
} tx_t;

static double gauss(void)
{
	double u1 = (rand() + 1.0) / (RAND_MAX + 2.0), u2 = (rand() + 1.0) / (RAND_MAX + 2.0);
	return sqrt(-2.0 * log(u1)) * cos(2.0 * M_PI * u2);
}

static void tone(tx_t *tx, double hz, double us)
{
	double end = tx->t_us + us;
	for (;;) {
		double t = (double)tx->n / tx->rate * 1e6;
		if (t >= end)
			break;
		if (tx->n == tx->cap) {
			tx->cap = tx->cap ? tx->cap * 2 : 1 << 20;
			tx->s = realloc(tx->s, tx->cap * sizeof *tx->s);
		}
		tx->phase += 2.0 * M_PI * hz / tx->rate;
		double v = (hz > 0 ? 0.5 * sin(tx->phase) : 0.0) + tx->noise * gauss();
		v = v > 0.99 ? 0.99 : v < -0.99 ? -0.99 : v;
		tx->s[tx->n++] = (int16_t)(v * 32767.0);
	}
	tx->t_us = end;
}

static void vis(tx_t *tx, uint8_t code)
{
	tone(tx, 1900, 300000);
	tone(tx, 1200, 10000);
	tone(tx, 1900, 300000);
	tone(tx, 1200, 30000);
	int ones = 0;
	for (int b = 0; b < 7; b++) {
		int one = (code >> b) & 1;
		ones += one;
		tone(tx, one ? 1100 : 1300, 30000);
	}
	int parity = (ones & 1) ^ ((code >> 7) & 1);	// bit 7 set: the wrong parity
	tone(tx, parity ? 1100 : 1300, 30000);
	tone(tx, 1200, 30000);
}

static double pix_hz(double v)
{
	v = v < 0 ? 0 : v > 1 ? 1 : v;
	return 1500.0 + 800.0 * v;
}

// A scan of w pixels over us microseconds, the pixel values from fn(i)
typedef double (*scan_fn)(int i, void *ctx);
static void scan(tx_t *tx, int w, double us, scan_fn fn, void *ctx)
{
	for (int i = 0; i < w; i++)
		tone(tx, pix_hz(fn(i, ctx)), us / w);
}

typedef struct {
	int w, lines, line;
	int ch;		// 0 R 1 G 2 B 3 Y 4 Cr 5 Cb
	int line2;	// a second line for the color difference average (PD, Robot)
} sc_t;

static void ycc(double r, double g, double b, double *y, double *cb, double *cr)
{
	*y = 0.299 * r + 0.587 * g + 0.114 * b;
	*cb = 0.5 + (-0.168736 * r - 0.331264 * g + 0.5 * b);
	*cr = 0.5 + (0.5 * r - 0.418688 * g - 0.081312 * b);
}

static double px(int i, void *ctx)
{
	sc_t *c = ctx;
	double r, g, b, y, cb, cr;
	card((i + 0.5) / c->w, (c->line + 0.5) / c->lines, &r, &g, &b);
	ycc(r, g, b, &y, &cb, &cr);
	if (c->ch >= 4 && c->line2 >= 0) {
		double r2, g2, b2, y2, cb2, cr2;
		card((i + 0.5) / c->w, (c->line2 + 0.5) / c->lines, &r2, &g2, &b2);
		ycc(r2, g2, b2, &y2, &cb2, &cr2);
		cb = (cb + cb2) / 2;
		cr = (cr + cr2) / 2;
	}
	switch (c->ch) {
	case 0: return r;
	case 1: return g;
	case 2: return b;
	case 3: return y;
	case 4: return cr;
	default: return cb;
	}
}

static void send(tx_t *tx, int mode)
{
	static const uint8_t code[] = { 8, 12, 44, 40, 60, 56, 76, 93, 99, 95, 96 };
	vis(tx, code[mode]);
	sc_t c = { 320, 256, 0, 0, -1 };
	switch (mode) {
	case SSTV_ROBOT36:
		c.lines = 240;
		for (c.line = 0; c.line < 240; c.line++) {
			tone(tx, 1200, 9000);
			tone(tx, 1500, 3000);
			c.ch = 3;
			c.line2 = -1;
			scan(tx, 320, 88000, px, &c);
			int even = (c.line & 1) == 0;
			tone(tx, even ? 1500 : 2300, 4500);
			tone(tx, 1900, 1500);
			c.ch = even ? 4 : 5;
			c.line2 = even ? c.line + 1 : c.line - 1;
			c.w = 160;
			scan(tx, 160, 44000, px, &c);
			c.w = 320;
		}
		break;
	case SSTV_ROBOT72:
		c.lines = 240;
		c.line2 = -1;
		for (c.line = 0; c.line < 240; c.line++) {
			tone(tx, 1200, 9000);
			tone(tx, 1500, 3000);
			c.ch = 3;
			scan(tx, 320, 138000, px, &c);
			tone(tx, 1500, 4500);
			tone(tx, 1900, 1500);
			c.ch = 4;
			c.w = 160;
			scan(tx, 160, 69000, px, &c);
			tone(tx, 2300, 4500);
			tone(tx, 1500, 1500);
			c.ch = 5;
			scan(tx, 160, 69000, px, &c);
			c.w = 320;
		}
		break;
	case SSTV_MARTIN1: case SSTV_MARTIN2: {
		double ch = mode == SSTV_MARTIN1 ? 146432 : 73216;
		for (c.line = 0; c.line < 256; c.line++) {
			tone(tx, 1200, 4862);
			tone(tx, 1500, 572);
			const int order[3] = { 1, 2, 0 };
			for (int k = 0; k < 3; k++) {
				c.ch = order[k];
				scan(tx, 320, ch, px, &c);
				tone(tx, 1500, 572);
			}
		}
		break;
	}
	case SSTV_SCOTTIE1: case SSTV_SCOTTIE2: case SSTV_SCOTTIEDX: {
		double ch = mode == SSTV_SCOTTIE1 ? 138240 : mode == SSTV_SCOTTIE2 ? 88064 : 345600;
		tone(tx, 1200, 9000);
		for (c.line = 0; c.line < 256; c.line++) {
			tone(tx, 1500, 1500);
			c.ch = 1;
			scan(tx, 320, ch, px, &c);
			tone(tx, 1500, 1500);
			c.ch = 2;
			scan(tx, 320, ch, px, &c);
			tone(tx, 1200, 9000);
			tone(tx, 1500, 1500);
			c.ch = 0;
			scan(tx, 320, ch, px, &c);
		}
		break;
	}
	default: {	// PD
		double ch = mode == SSTV_PD50 ? 91520 : mode == SSTV_PD90 ? 170240 : mode == SSTV_PD120 ? 121600 : 183040;
		c.w = mode == SSTV_PD120 || mode == SSTV_PD180 ? 640 : 320;
		c.lines = mode == SSTV_PD120 || mode == SSTV_PD180 ? 496 : 256;
		for (int p = 0; p < c.lines / 2; p++) {
			tone(tx, 1200, 20000);
			tone(tx, 1500, 2080);
			c.line = 2 * p;
			c.line2 = -1;
			c.ch = 3;
			scan(tx, c.w, ch, px, &c);
			c.line2 = 2 * p + 1;
			c.ch = 4;
			scan(tx, c.w, ch, px, &c);
			c.ch = 5;
			scan(tx, c.w, ch, px, &c);
			c.line = 2 * p + 1;
			c.line2 = -1;
			c.ch = 3;
			scan(tx, c.w, ch, px, &c);
		}
		break;
	}
	}
	tone(tx, 0, 200000);	// silence after
}

// --- decode and compare ---

typedef struct {
	double err;		// mean absolute RGB error over the card's smooth parts, 0..255
	double err_y;		// the same for luma only
	int rows, mode, state;
	int16_t slant;
} result_t;

static result_t run(int mode, double noise, double rate_ppm, int gap_ms)
{
	tx_t tx = { 0 };
	tx.rate = 8000.0 * (1.0 + rate_ppm * 1e-6);
	tx.noise = noise;
	srand(1);
	tone(&tx, 0, 100000);
	send(&tx, mode);
	sstv_clear();
	sstv_rx_start(8000);
	size_t gap_at = (size_t)(tx.n * 0.4), gap_n = (size_t)gap_ms * 8u;
	for (size_t i = 0; i < tx.n;) {
		size_t k = tx.n - i < 160 ? tx.n - i : 160;
		if (gap_n && i >= gap_at && i < gap_at + gap_n) {
			sstv_rx_gap((uint32_t)k);
		} else {
			sstv_rx_feed(tx.s + i, (uint32_t)k);
		}
		i += k;
	}
	free(tx.s);
	sstv_status_t st;
	sstv_status(&st);
	result_t r = { 0, 0, st.rows, st.mode, st.state, st.slant_ppm };
	double sum = 0, sum_y = 0;
	int n = 0;
	for (int y = 2; y < (int)SSTV_H - 2; y++) {
		double v = (y + 0.5) / SSTV_H;
		if (fabs(v - 1.0 / 3.0) < 0.04 || fabs(v - 2.0 / 3.0) < 0.04)
			continue;	// where the card's parts meet
		for (int x = 4; x < (int)SSTV_W - 4; x++) {
			double u = (x + 0.5) / SSTV_W;
			if (v < 1.0 / 3.0 && fabs(u * 8.0 - floor(u * 8.0 + 0.5)) < 0.2)
				continue;	// a bar's edge
			if (gap_ms && y >= 40 && y < 64)
				continue;	// the gap's rows
			double cr, cg, cb, cy, dummy1, dummy2;
			card(u, v, &cr, &cg, &cb);
			ycc(cr, cg, cb, &cy, &dummy1, &dummy2);
			uint8_t rr, gg, bb, yy, ub, vr;
			sstv_rgb((uint16_t)x, (uint16_t)y, &rr, &gg, &bb);
			sstv_ycc((uint16_t)x, (uint16_t)y, &yy, &ub, &vr);
			sum += (fabs(rr - cr * 255) + fabs(gg - cg * 255) + fabs(bb - cb * 255)) / 3.0;
			sum_y += fabs(yy - cy * 255);
			n++;
		}
	}
	r.err = sum / n;
	r.err_y = sum_y / n;
	return r;
}

// Where the card's first bar edge (white to yellow: blue falls) lands, in pixels from where it belongs
static double edge_shift(void)
{
	int y = 20;
	double best = 0;
	int at = -1;
	for (int x = 10; x < 30; x++) {
		uint8_t r0, g0, b0, r1, g1, b1;
		sstv_rgb((uint16_t)x, (uint16_t)y, &r0, &g0, &b0);
		sstv_rgb((uint16_t)(x + 1), (uint16_t)y, &r1, &g1, &b1);
		double dd = (double)b0 - b1;
		if (dd > best) {
			best = dd;
			at = x;
		}
	}
	return at < 0 ? 99 : (at + 1) - 20.0;
}

int main(void)
{
	for (int m = 0; m < SSTV_MODES; m++) {
		result_t r = run(m, 0.0, 0.0, 0);
		double sh = edge_shift();
		printf("%-11s rows %3d state %d err %5.1f luma %5.1f edge %+.0f\n", sstv_mode_name((uint8_t)m), r.rows,
		       r.state, r.err, r.err_y, sh);
		CHECK(r.mode == m);
		CHECK(r.rows == (int)SSTV_H);
		CHECK(r.state == SSTV_DONE);
		CHECK(r.err < 10.0);
		CHECK(r.err_y < 6.0);
		CHECK(fabs(sh) <= 1.0);
	}
	// Noise: about 10 dB below the tone
	result_t r = run(SSTV_MARTIN1, 0.12, 0.0, 0);
	printf("noisy      rows %3d err %5.1f luma %5.1f\n", r.rows, r.err, r.err_y);
	CHECK(r.mode == SSTV_MARTIN1 && r.rows == (int)SSTV_H && r.err < 20.0);
	// A sender whose sample clock runs 500 ppm fast: the loop takes the slant out
	for (int m = SSTV_MARTIN1; m <= SSTV_PD120; m += SSTV_PD120 - SSTV_MARTIN1) {
		r = run(m, 0.0, 500.0, 0);
		double sh = edge_shift();
		printf("slant %-8s rows %3d err %5.1f slant %d ppm edge %+.0f\n", sstv_mode_name((uint8_t)m), r.rows,
		       r.err, r.slant, sh);
		CHECK(r.mode == m && r.rows == (int)SSTV_H && r.err < 12.0);
		CHECK(r.slant > 300 && r.slant < 700);	// the sender's clock 500 ppm fast: its lines 500 ppm longer to us
	}
	// Half a second of the audio missing (the squelch closed): the picture goes on after it
	r = run(SSTV_SCOTTIE1, 0.0, 0.0, 500);
	printf("gap        rows %3d err %5.1f\n", r.rows, r.err);
	CHECK(r.mode == SSTV_SCOTTIE1 && r.rows == (int)SSTV_H && r.err < 12.0);
	// A VIS code with its parity wrong starts nothing
	{
		tx_t tx = { 0 };
		tx.rate = 8000;
		tone(&tx, 0, 50000);
		vis(&tx, 44 | 0x80);
		tone(&tx, 1500, 500000);
		sstv_clear();
		sstv_rx_start(8000);
		sstv_rx_feed(tx.s, (uint32_t)tx.n);
		free(tx.s);
		sstv_status_t st;
		sstv_status(&st);
		CHECK(st.state == SSTV_IDLE && st.mode == SSTV_MODES);
	}
	// The SSTV command (docs/spec/sstv.md 7): INFO, then READ gives sstv_rgb's pixels and the serial
	{
		run(SSTV_ROBOT36, 0.0, 0.0, 0);
		uint8_t out[1024], req[7] = { DL_SSTV_OP_INFO };
		size_t n = debuglink_cmd_sstv(req, 1, out, sizeof out);
		sstv_status_t st;
		sstv_status(&st);
		CHECK(n == 18 && out[0] == DL_ST_OK && out[1] == SSTV_DONE && out[2] == SSTV_ROBOT36);
		CHECK((out[3] | out[4] << 8) == (int)SSTV_H && (out[9] | out[10] << 8) == (int)SSTV_W);
		uint32_t first = 5000;
		req[0] = DL_SSTV_OP_READ;
		req[1] = (uint8_t)first;
		req[2] = (uint8_t)(first >> 8);
		req[3] = req[4] = 0;
		req[5] = 0xE8;	// 1000 asked: as many as fit
		req[6] = 0x03;
		n = debuglink_cmd_sstv(req, 7, out, sizeof out);
		CHECK(out[0] == DL_ST_OK && n == 5 + 3 * 339);
		CHECK((uint32_t)(out[1] | out[2] << 8 | out[3] << 16 | (uint32_t)out[4] << 24) == st.serial);
		int same = 1;
		for (uint32_t i = 0; i < 339; i++) {
			uint8_t pr, pg, pb;
			sstv_rgb((uint16_t)((first + i) % SSTV_W), (uint16_t)((first + i) / SSTV_W), &pr, &pg, &pb);
			same &= out[5 + 3 * i] == pr && out[6 + 3 * i] == pg && out[7 + 3 * i] == pb;
		}
		CHECK(same);
		first = SSTV_W * SSTV_H - 2;	// the last two pixels only
		req[1] = (uint8_t)first;
		req[2] = (uint8_t)(first >> 8);
		req[3] = (uint8_t)(first >> 16);
		CHECK(debuglink_cmd_sstv(req, 7, out, sizeof out) == 5 + 3 * 2);
		sstv_clear();
		CHECK(debuglink_cmd_sstv(req, 7, out, sizeof out) == 1 && out[0] == DL_ST_REFUSED);	// no picture
	}
	if (failures) {
		printf("# FAILED sstvTest: %d\n", failures);
		return 1;
	}
	printf("# PASSED sstvTest\n");
	return 0;
}
