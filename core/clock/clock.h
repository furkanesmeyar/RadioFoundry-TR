// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The clock (docs/spec/clock.md): UTC as Unix seconds. Kept by the platform's real-time clock where the board has one
// (hal_system_t.rtc_*), otherwise counted from hal_millis() since it was set. Set from the computer (the debug link's
// CLOCK), from a GPS or computer NMEA fix (position.c), or by hand (Settings > Location > Clock).
#ifndef CLOCK_H
#define CLOCK_H

#include <stdbool.h>
#include <stdint.h>

#define CLOCK_MIN_S	1767225600u	// 2026-01-01 00:00:00 UTC: an earlier time is not a time this firmware runs at
#define CLOCK_MAX_S	4102444799u	// 2099-12-31 23:59:59 UTC: the end of a real-time clock's calendar

// Where the time came from, last set (clock_source)
enum {
	CLOCK_SRC_NONE = 0,	// not set
	CLOCK_SRC_RTC,		// kept by the real-time clock from before this start
	CLOCK_SRC_PC,		// the debug link
	CLOCK_SRC_GPS,		// a GPS or computer NMEA fix
	CLOCK_SRC_MANUAL,	// typed in
};

typedef struct {
	uint16_t year;			// 1970..2105
	uint8_t month, day;		// 1..12, 1..31
	uint8_t hour, min, sec;
	uint8_t wday;			// 0 = Sunday
} clock_tm_t;

// The time now: false while it was never set (and the real-time clock has none)
bool clock_now(uint32_t *unix_s);
// Set the time (CLOCK_MIN_S..CLOCK_MAX_S, else false); the real-time clock too where there is one
bool clock_set(uint32_t unix_s, uint8_t src);
// A GPS or NMEA time: sets the clock only when it is unset or off by 2 s or more, so a fix a second doesn't write the
// real-time clock every second
void clock_sync(uint32_t unix_s, uint8_t src);
uint8_t clock_source(void);
// Forget the time (the host tests and the simulator between flows); a real-time clock keeps its own
void clock_forget(void);
// The board has a real-time clock (hal_system_t.rtc_*): the time may outlive a restart
bool clock_has_rtc(void);

// Calendar arithmetic, UTC, no 64-bit division
void clock_split(uint32_t unix_s, clock_tm_t *t);
// False for a date that doesn't exist or lies outside 1970..2105
bool clock_join(const clock_tm_t *t, uint32_t *unix_s);
// NMEA's ddmmyy and hhmmss (two-digit year 00..99 = 2000..2099) to Unix seconds
bool clock_from_nmea(uint32_t date_ddmmyy, uint32_t utc_hms, uint32_t *unix_s);
// ... and back
void clock_to_nmea(uint32_t unix_s, uint32_t *date_ddmmyy, uint32_t *utc_hms);

#endif
