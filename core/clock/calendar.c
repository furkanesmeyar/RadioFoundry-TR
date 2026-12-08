// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The clock's calendar arithmetic (clock.h): UTC civil dates and Unix seconds, 32-bit only. No board and no state, so
// the host tests and the simulator use it as it is.
#include "config.h"
#if CONFIG_CLOCK
#include "clock.h"

#define DAY_S		86400u

// Days since 1970-01-01 of a civil date (proleptic Gregorian, eras of 400 years: 146097 days)
static uint32_t days_from_civil(unsigned y, unsigned m, unsigned d)
{
	y -= m <= 2;
	unsigned era = y / 400u, yoe = y - era * 400u;
	unsigned doy = (153u * (m > 2 ? m - 3 : m + 9) + 2u) / 5u + d - 1u;
	unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
	return era * 146097u + doe - 719468u;
}

void clock_split(uint32_t unix_s, clock_tm_t *t)
{
	uint32_t days = unix_s / DAY_S, rem = unix_s % DAY_S;
	t->hour = (uint8_t)(rem / 3600u);
	t->min = (uint8_t)(rem / 60u % 60u);
	t->sec = (uint8_t)(rem % 60u);
	t->wday = (uint8_t)((days + 4u) % 7u);		// 1970-01-01 was a Thursday
	uint32_t z = days + 719468u, era = z / 146097u, doe = z - era * 146097u;
	uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
	uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u), mp = (5u * doy + 2u) / 153u;
	uint32_t m = mp < 10u ? mp + 3u : mp - 9u;
	t->day = (uint8_t)(doy - (153u * mp + 2u) / 5u + 1u);
	t->month = (uint8_t)m;
	t->year = (uint16_t)(yoe + era * 400u + (m <= 2u));
}

bool clock_join(const clock_tm_t *t, uint32_t *unix_s)
{
	static const uint8_t mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	if (t->year < 1970u || t->year > 2105u || t->month < 1u || t->month > 12u || t->day < 1u || t->hour > 23u ||
	    t->min > 59u || t->sec > 59u)
		return false;
	bool leap = (t->year % 4u == 0 && t->year % 100u != 0) || t->year % 400u == 0;
	if (t->day > mdays[t->month - 1] + (t->month == 2 && leap))
		return false;
	uint32_t days = days_from_civil(t->year, t->month, t->day);
	if (days > 0xFFFFFFFFu / DAY_S)
		return false;
	uint32_t s = days * DAY_S, add = t->hour * 3600u + t->min * 60u + t->sec;
	if (s > 0xFFFFFFFFu - add)
		return false;
	*unix_s = s + add;
	return true;
}

bool clock_from_nmea(uint32_t date_ddmmyy, uint32_t utc_hms, uint32_t *unix_s)
{
	clock_tm_t t = {
		.year = (uint16_t)(2000u + date_ddmmyy % 100u), .month = (uint8_t)(date_ddmmyy / 100u % 100u),
		.day = (uint8_t)(date_ddmmyy / 10000u), .hour = (uint8_t)(utc_hms / 10000u),
		.min = (uint8_t)(utc_hms / 100u % 100u), .sec = (uint8_t)(utc_hms % 100u),
	};
	return date_ddmmyy <= 311299u && utc_hms <= 235959u && clock_join(&t, unix_s);
}

void clock_to_nmea(uint32_t unix_s, uint32_t *date_ddmmyy, uint32_t *utc_hms)
{
	clock_tm_t t;
	clock_split(unix_s, &t);
	*date_ddmmyy = t.day * 10000u + t.month * 100u + t.year % 100u;
	*utc_hms = t.hour * 10000u + t.min * 100u + t.sec;
}
#endif
