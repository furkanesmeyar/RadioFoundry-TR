// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The band scope (docs/spec/scope.md): the receiver steps across a span of frequencies, one point every
// SCOPE_STEP_MS, and reads the signal level at each. A finished sweep is published for Tools > Scope, which draws it as
// a spectrum and a waterfall. This file is the sweep alone, no RTOS and no board: radio_sm.c owns the receiver while
// the scope runs, tunes the points this file names and hands it the levels; the radio task paces the steps.
#ifndef SCOPE_H
#define SCOPE_H

#include <stdint.h>
#include <stdbool.h>

#define SCOPE_MAX_POINTS	160	// one a pixel on the 160 px class; wider panels draw a point over several
#define SCOPE_STEP_MS		4	// tune, then read this long after: the AT1846S reading settles in about 2 ms
					// (hardware-dm1701.md 5.9; measured on the bench, 2026-12-08)
#define SCOPE_LEVEL_NONE	0	// a level byte: dBm + SCOPE_LEVEL_OFFSET, 0 = not read
#define SCOPE_LEVEL_OFFSET	160

// A finished sweep, as the UI copies it (scope_copy)
typedef struct {
	uint32_t lo_hz, step_hz;	// point i is lo_hz + i * step_hz
	uint16_t n;			// points
	uint32_t sweeps;		// finished sweeps since the start: the UI draws a row for each new one
	uint8_t level[SCOPE_MAX_POINTS];
} scope_sweep_t;

// Start a sweep of n points from lo_hz in step_hz (n is clamped to SCOPE_MAX_POINTS, at least 2); returns the first
// frequency to tune. Starting again with other figures begins a new sweep
uint32_t scope_start(uint32_t lo_hz, uint32_t step_hz, uint16_t n);
void scope_stop(void);
bool scope_running(void);
// The level read at the frequency scope_start or the last scope_level named (dBm), and the next frequency to tune.
// A finished sweep is published before it returns
uint32_t scope_level(int16_t dbm);
// The last finished sweep: false while none has finished since the start, or when the copy raced a publish
bool scope_copy(scope_sweep_t *out);

#endif
