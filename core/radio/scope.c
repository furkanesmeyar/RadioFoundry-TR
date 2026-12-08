// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The band scope's sweep (scope.h). One writer (the radio task) and one reader (the UI task): the finished sweep is
// published under a sequence counter, odd while it is written, so the reader copies it without a lock and tries again
// when the counter moved.
#include "config.h"
#if CONFIG_SCOPE
#include <string.h>
#include "scope.h"

static struct {
	bool on;
	uint32_t lo_hz, step_hz;
	uint16_t n, i;			// points; the point being read
	uint8_t level[SCOPE_MAX_POINTS];	// the sweep in progress
} cur;

static struct {
	volatile uint32_t seq;		// odd while the writer copies a sweep in
	scope_sweep_t s;
} pub;

uint32_t scope_start(uint32_t lo_hz, uint32_t step_hz, uint16_t n)
{
	n = n < 2 ? 2 : n > SCOPE_MAX_POINTS ? SCOPE_MAX_POINTS : n;
	cur.on = true;
	cur.lo_hz = lo_hz;
	cur.step_hz = step_hz;
	cur.n = n;
	cur.i = 0;
	memset(cur.level, SCOPE_LEVEL_NONE, sizeof cur.level);
	pub.seq++;
	__sync_synchronize();
	pub.s.lo_hz = lo_hz;
	pub.s.step_hz = step_hz;
	pub.s.n = n;
	pub.s.sweeps = 0;
	memset(pub.s.level, SCOPE_LEVEL_NONE, sizeof pub.s.level);
	__sync_synchronize();
	pub.seq++;
	return lo_hz;
}

void scope_stop(void)
{
	cur.on = false;
}

bool scope_running(void)
{
	return cur.on;
}

uint32_t scope_level(int16_t dbm)
{
	if (!cur.on)
		return 0;
	int v = dbm + SCOPE_LEVEL_OFFSET;
	cur.level[cur.i] = (uint8_t)(v < 1 ? 1 : v > 255 ? 255 : v);
	if (++cur.i >= cur.n) {
		cur.i = 0;
		pub.seq++;			// odd: being written
		__sync_synchronize();
		memcpy(pub.s.level, cur.level, sizeof pub.s.level);
		pub.s.sweeps++;
		__sync_synchronize();
		pub.seq++;
	}
	return cur.lo_hz + (uint32_t)cur.i * cur.step_hz;
}

bool scope_copy(scope_sweep_t *out)
{
	uint32_t a = pub.seq;
	__sync_synchronize();
	if (a & 1u)
		return false;
	memcpy(out, (const void *)&pub.s, sizeof *out);
	__sync_synchronize();
	return pub.seq == a && out->sweeps > 0;
}
#endif
