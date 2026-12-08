// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The clock (clock.h, docs/spec/clock.md). With a real-time clock every read asks it, so the time stays right across
// hal_millis() wrapping and through a stop of the RTOS tick; without one the time is a base (Unix seconds at a
// hal_millis() instant), rebased as it is read so the millisecond count never runs a day past it.
#include "config.h"
#if CONFIG_CLOCK
#include "clock.h"
#include "board.h"
#include "hal_time.h"

#define DAY_S		86400u
#define SYNC_SLACK_S	2u

static struct {
	volatile uint32_t seq;		// odd while written
	uint32_t base_s, base_ms;	// without a real-time clock: base_s at hal_millis() == base_ms; base_s 0 = unset
	uint8_t src;
	bool rtc_checked;
} c;

bool clock_has_rtc(void)
{
	return board.system != NULL && board.system->rtc_get != NULL && board.system->rtc_set != NULL;
}

static bool rtc_now(uint32_t *unix_s)
{
	hal_datetime_t d;
	if (!board.system->rtc_get(&d))
		return false;
	clock_tm_t t = { .year = d.year, .month = d.month, .day = d.day, .hour = d.hour, .min = d.min, .sec = d.sec };
	return clock_join(&t, unix_s) && *unix_s >= CLOCK_MIN_S;
}

bool clock_now(uint32_t *unix_s)
{
	if (clock_has_rtc()) {
		bool ok = rtc_now(unix_s);
		if (!c.rtc_checked) {
			c.rtc_checked = true;	// the first read after start: a time kept from before is the RTC's
			if (ok && c.src == CLOCK_SRC_NONE)
				c.src = CLOCK_SRC_RTC;
		}
		return ok;
	}
	for (int k = 0; k < 4; k++) {
		uint32_t q = c.seq;
		__sync_synchronize();
		uint32_t base_s = c.base_s, base_ms = c.base_ms;
		__sync_synchronize();
		if ((q & 1u) || q != c.seq)
			continue;
		if (base_s == 0)
			return false;
		uint32_t el = hal_millis() - base_ms;
		*unix_s = base_s + el / 1000u;
		if (el >= DAY_S * 1000u) {	// rebase before hal_millis() can wrap past it (49 days)
			uint32_t whole = el / 1000u;
			c.seq++;
			__sync_synchronize();
			if (c.base_s == base_s) {
				c.base_s = base_s + whole;
				c.base_ms = base_ms + whole * 1000u;
			}
			__sync_synchronize();
			c.seq++;
		}
		return true;
	}
	return false;
}

bool clock_set(uint32_t unix_s, uint8_t src)
{
	if (unix_s < CLOCK_MIN_S || unix_s > CLOCK_MAX_S)
		return false;
	if (clock_has_rtc()) {
		clock_tm_t t;
		clock_split(unix_s, &t);
		hal_datetime_t d = { t.year, t.month, t.day, t.hour, t.min, t.sec };
		if (!board.system->rtc_set(&d))
			return false;
	} else {
		c.seq++;
		__sync_synchronize();
		c.base_s = unix_s;
		c.base_ms = hal_millis();
		__sync_synchronize();
		c.seq++;
	}
	c.src = src;
	c.rtc_checked = true;
	return true;
}

void clock_sync(uint32_t unix_s, uint8_t src)
{
	uint32_t now;
	if (clock_now(&now) && (now > unix_s ? now - unix_s : unix_s - now) < SYNC_SLACK_S) {
		c.src = src;
		return;
	}
	(void)clock_set(unix_s, src);
}

void clock_forget(void)
{
	c.seq++;
	__sync_synchronize();
	c.base_s = 0;
	__sync_synchronize();
	c.seq++;
	c.src = CLOCK_SRC_NONE;
	c.rtc_checked = false;
}

uint8_t clock_source(void)
{
	uint32_t now;
	(void)clock_now(&now);	// the first call decides whether the RTC kept a time
	return c.src;
}
#endif
