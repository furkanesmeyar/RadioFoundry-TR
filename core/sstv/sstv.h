// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// SSTV receive (docs/spec/sstv.md): FM receive audio in, a picture out. The decoder finds the VIS code that names the
// mode, follows the line sync and keeps the picture at SSTV_W x SSTV_H: luma at every pixel (5 bits), the color
// difference at a quarter of that each way (40 x 30, 8 bits). No RTOS, no board: the radio task feeds it
// (core/aprs/aprs_ax25.c, the APRS receive path's audio), the UI reads the picture (core/ui/ui_sstv.c), the host tests
// run it on generated audio (tests/host/sstvTest.c).
#ifndef CORE_SSTV_H
#define CORE_SSTV_H

#include <stdbool.h>
#include <stdint.h>

#define SSTV_W		160u	// the kept picture: the 160 x 120 panel's size, every mode scaled to it
#define SSTV_H		120u
#define SSTV_CW		(SSTV_W / 4u)	// the color difference's grid
#define SSTV_CH		(SSTV_H / 4u)

typedef enum {
	SSTV_ROBOT36, SSTV_ROBOT72, SSTV_MARTIN1, SSTV_MARTIN2, SSTV_SCOTTIE1, SSTV_SCOTTIE2, SSTV_SCOTTIEDX,
	SSTV_PD50, SSTV_PD90, SSTV_PD120, SSTV_PD180, SSTV_MODES
} sstv_mode_t;

typedef enum {
	SSTV_IDLE,	// waiting for a VIS code (a picture from before may be kept)
	SSTV_RX,	// a picture coming in
	SSTV_DONE,	// the last picture is whole (or stopped), waiting for the next
} sstv_state_t;

typedef struct {
	uint8_t state;		// sstv_state_t
	uint8_t mode;		// sstv_mode_t of the picture kept (SSTV_MODES: none)
	uint16_t rows;		// rows of it decoded, 0..SSTV_H
	uint32_t serial;	// pictures started since the start: the screen redraws on a new one
	uint32_t vis_bad;	// VIS codes that failed their parity or named no mode we decode
	int16_t slant_ppm;	// the line clock's correction against the mode's (the sender's clock, ours)
	// What the decoder hears (the debug link's sstv.* keys): samples fed and lost to gaps since the start, the
	// largest sample, the smoothed frequency now, the longest VIS leader (1900 Hz) heard
	uint32_t fed, gap;
	uint16_t peak;
	uint16_t freq_hz;
	uint16_t lead_max_ms;
} sstv_status_t;

const char *sstv_mode_name(uint8_t mode);	// "Robot 36" ...; "" for SSTV_MODES
uint8_t sstv_mode_by_vis(uint8_t vis);		// SSTV_MODES: none

// The decoder (one task: the radio task's receive service, or a test)
void sstv_rx_start(uint32_t rate_hz);	// from silence: waits for a VIS code, keeps the picture; rate 8000..16000
void sstv_rx_feed(const int16_t *pcm, uint32_t n);
void sstv_rx_gap(uint32_t samples);	// that much audio missing (the stream stopped: squelch): time goes on
void sstv_status(sstv_status_t *out);	// any task
void sstv_clear(void);			// forget the picture (the decoder keeps waiting)

// The picture, any task (a row being written may show half old): luma 0..255, color difference 0..255 around 128,
// bilinear between the grid's points
void sstv_ycc(uint16_t x, uint16_t y, uint8_t *yy, uint8_t *cb, uint8_t *cr);
void sstv_rgb(uint16_t x, uint16_t y, uint8_t *r, uint8_t *g, uint8_t *b);

// Whether the receive path should run for SSTV (the screen open): set by the UI, read by the radio task
void sstv_listen(bool on);
bool sstv_listening(void);

#endif
