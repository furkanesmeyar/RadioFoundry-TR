// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The clock (core/clock, docs/spec/clock.md): the calendar both ways, NMEA fields, the range clock_set takes, and the
// clock without a real-time clock counting from hal_millis() through its wrap.
#include <stdio.h>
#include <string.h>
#include "board.h"
#include "clock/clock.h"

static int failures, checks;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint32_t fake_ms;
uint32_t hal_millis(void) { return fake_ms; }
const board_t board;			// no system: the clock counts from hal_millis()

static bool join(unsigned y, unsigned mo, unsigned d, unsigned h, unsigned mi, unsigned s, uint32_t *out)
{
	clock_tm_t t = { .year = (uint16_t)y, .month = (uint8_t)mo, .day = (uint8_t)d, .hour = (uint8_t)h,
			 .min = (uint8_t)mi, .sec = (uint8_t)s };
	return clock_join(&t, out);
}

int main(void)
{
	uint32_t s;
	clock_tm_t t;
	// The calendar, both ways
	CHECK(join(2026, 12, 9, 14, 30, 0, &s) && s == 1796826600u);
	clock_split(1796826600u, &t);
	CHECK(t.year == 2026 && t.month == 12 && t.day == 9 && t.hour == 14 && t.min == 30 && t.sec == 0 && t.wday == 3);
	CHECK(join(2028, 2, 29, 23, 59, 59, &s) && s == 1835481599u);	// a leap day
	CHECK(!join(2027, 2, 29, 0, 0, 0, &s) && !join(2026, 4, 31, 0, 0, 0, &s) && !join(2026, 13, 1, 0, 0, 0, &s));
	CHECK(join(2000, 3, 1, 0, 0, 0, &s) && s == 951868800u);	// 2000 was a leap year: the 400-year rule
	CHECK(join(2099, 12, 31, 23, 59, 59, &s) && s == CLOCK_MAX_S);
	CHECK(join(1970, 1, 1, 0, 0, 0, &s) && s == 0);
	for (uint32_t x = 0; x < 4291747199u; x += 86399u * 37u) {	// every split joins back, to 2105-12-31
		clock_split(x, &t);
		CHECK(clock_join(&t, &s) && s == x);
	}
	// NMEA's ddmmyy hhmmss
	uint32_t d, h;
	CHECK(clock_from_nmea(91226u, 143000u, &s) && s == 1796826600u);
	clock_to_nmea(1796826600u, &d, &h);
	CHECK(d == 91226u && h == 143000u);
	CHECK(!clock_from_nmea(320126u, 0, &s) && !clock_from_nmea(10126u, 246000u, &s));
	// Unset, then set; before 2026 and past 2099 refused
	CHECK(!clock_now(&s) && clock_source() == CLOCK_SRC_NONE && !clock_has_rtc());
	CHECK(!clock_set(1700000000u, CLOCK_SRC_PC) && !clock_set(CLOCK_MAX_S + 1u, CLOCK_SRC_PC));
	fake_ms = 0xFFFF0000u;					// 65 s before hal_millis() wraps
	CHECK(clock_set(1796826600u, CLOCK_SRC_MANUAL) && clock_now(&s) && s == 1796826600u);
	CHECK(clock_source() == CLOCK_SRC_MANUAL);
	fake_ms += 1999u;
	CHECK(clock_now(&s) && s == 1796826601u);
	fake_ms += 100000u;					// past the wrap
	CHECK(clock_now(&s) && s == 1796826701u);
	fake_ms += 3u * 86400000u;			// days on: rebased as it is read, still whole seconds
	CHECK(clock_now(&s) && s == 1796826701u + 3u * 86400u);
	fake_ms += 40u * 86400000u;
	CHECK(clock_now(&s) && s == 1796826701u + 43u * 86400u);
	// A GPS time within 2 s only takes over as the source; one further off sets the clock
	uint32_t now;
	clock_now(&now);
	clock_sync(now + 1u, CLOCK_SRC_GPS);
	CHECK(clock_now(&s) && s == now && clock_source() == CLOCK_SRC_GPS);
	clock_sync(now + 30u, CLOCK_SRC_GPS);
	CHECK(clock_now(&s) && s == now + 30u);
	clock_forget();
	CHECK(!clock_now(&s) && clock_source() == CLOCK_SRC_NONE);
	printf("clockTest: %d checks, %d failures\n", checks, failures);
	return failures != 0;
}
