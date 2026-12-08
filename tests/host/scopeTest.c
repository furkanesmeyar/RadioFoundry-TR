// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The band scope's sweep (core/radio/scope.c, docs/spec/scope.md): the frequencies it names, a finished sweep
// published whole with its count, the clamps, and a stop.
#include <stdio.h>
#include <string.h>
#include "radio/scope.h"

static int failures, checks;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

int main(void)
{
	scope_sweep_t s;
	CHECK(!scope_running() && !scope_copy(&s));
	// Five points from 433.000 MHz in 25 kHz: the first is tuned at the start, each level names the next
	CHECK(scope_start(433000000u, 25000u, 5) == 433000000u && scope_running());
	CHECK(!scope_copy(&s));				// nothing finished yet
	CHECK(scope_level(-110) == 433025000u);
	CHECK(scope_level(-100) == 433050000u);
	CHECK(scope_level(-70) == 433075000u);
	CHECK(scope_level(-105) == 433100000u);
	CHECK(scope_level(-200) == 433000000u);		// the fifth: the sweep is published, the next starts again
	CHECK(scope_copy(&s) && s.sweeps == 1 && s.n == 5 && s.lo_hz == 433000000u && s.step_hz == 25000u);
	CHECK(s.level[0] == 50 && s.level[2] == 90 && s.level[4] == 1);	// dBm + 160; a level off the scale stays readable
	CHECK(s.level[5] == SCOPE_LEVEL_NONE);
	for (int i = 0; i < 5; i++)
		scope_level(-90);
	CHECK(scope_copy(&s) && s.sweeps == 2 && s.level[0] == 70 && s.level[2] == 70);
	// The point count is clamped to 2 .. SCOPE_MAX_POINTS; a new start begins a new count
	scope_start(144000000u, 1000u, 1);
	CHECK(scope_level(-100) == 144001000u && scope_level(-100) == 144000000u);
	CHECK(scope_copy(&s) && s.n == 2 && s.sweeps == 1);
	scope_start(144000000u, 1000u, 999);
	for (int i = 0; i < SCOPE_MAX_POINTS - 1; i++)
		scope_level(-100);
	CHECK(!scope_copy(&s));				// one point short of SCOPE_MAX_POINTS
	scope_level(-100);
	CHECK(scope_copy(&s) && s.n == SCOPE_MAX_POINTS);
	// Stopped: no more frequencies, the last sweep stays readable
	scope_stop();
	CHECK(!scope_running() && scope_level(-50) == 0 && scope_copy(&s) && s.sweeps == 1);
	printf("scopeTest: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
