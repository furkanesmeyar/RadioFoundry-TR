// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The CLOCK command (docs/spec/clock.md 4): the clock read, or set from the computer's. tools/rfclock.py drives it.
#include "config.h"
#include "debuglink/debuglink.h"
#include "debuglink/debuglink_proto.h"

#if CONFIG_CLOCK
#include "clock/clock.h"

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

size_t debuglink_cmd_clock(const uint8_t *req, uint16_t len, uint8_t *out, size_t cap)
{
	if (len < 1u || cap < 8u) {
		out[0] = DL_ST_BAD_ARG;
		return 1u;
	}
	switch (req[0]) {
	case DL_CLOCK_OP_GET: {		// -> set u8, Unix seconds u32 (0 unset), source u8, real-time clock u8
		uint32_t now = 0;
		bool set = clock_now(&now);
		out[0] = DL_ST_OK;
		out[1] = set;
		put32(out + 2, set ? now : 0u);
		out[6] = clock_source();
		out[7] = clock_has_rtc();
		return 8u;
	}
	case DL_CLOCK_OP_SET:		// Unix seconds u32 -> none; refused outside 2026..2099 or when the RTC refuses
		if (len < 5u) {
			out[0] = DL_ST_BAD_ARG;
			return 1u;
		}
		out[0] = clock_set((uint32_t)req[1] | (uint32_t)req[2] << 8 | (uint32_t)req[3] << 16 |
				   (uint32_t)req[4] << 24, CLOCK_SRC_PC) ? DL_ST_OK : DL_ST_REFUSED;
		return 1u;
	default:
		out[0] = DL_ST_BAD_ARG;
		return 1u;
	}
}
#else
size_t debuglink_cmd_clock(const uint8_t *req, uint16_t len, uint8_t *out, size_t cap)
{
	(void)req;
	(void)len;
	(void)cap;
	out[0] = DL_ST_UNAVAILABLE;
	return 1u;
}
#endif
