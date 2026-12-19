// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// The SSTV command (docs/spec/sstv.md 7): the kept picture's state, and its pixels as RGB for a PC to save.
// tools/rfsstv.py drives it.
#include "config.h"
#include "debuglink/debuglink.h"
#include "debuglink/debuglink_proto.h"

#if CONFIG_SSTV
#include "sstv/sstv.h"

static void put16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
	put16(p, (uint16_t)v);
	put16(p + 2, (uint16_t)(v >> 16));
}

size_t debuglink_cmd_sstv(const uint8_t *req, uint16_t len, uint8_t *out, size_t cap)
{
	if (len < 1u || cap < 16u) {
		out[0] = DL_ST_BAD_ARG;
		return 1u;
	}
	sstv_status_t st;
	sstv_status(&st);
	switch (req[0]) {
	case DL_SSTV_OP_INFO:	// -> state u8, mode u8 (SSTV_MODES: none), rows u16, serial u32, width u16, height u16,
				//    listening u8, VIS codes refused u32
		out[0] = DL_ST_OK;
		out[1] = st.state;
		out[2] = st.mode;
		put16(out + 3, st.rows);
		put32(out + 5, st.serial);
		put16(out + 9, SSTV_W);
		put16(out + 11, SSTV_H);
		out[13] = sstv_listening() ? 1u : 0u;
		put32(out + 14, st.vis_bad);
		return 18u;
	case DL_SSTV_OP_READ: {	// first pixel u32, count u16 -> serial u32, then R G B a pixel, as many as fit
		if (len < 7u) {
			out[0] = DL_ST_BAD_ARG;
			return 1u;
		}
		uint32_t first = (uint32_t)req[1] | (uint32_t)req[2] << 8 | (uint32_t)req[3] << 16 | (uint32_t)req[4] << 24;
		uint32_t n = (uint32_t)req[5] | (uint32_t)req[6] << 8, total = SSTV_W * SSTV_H;
		if (st.mode >= SSTV_MODES || first >= total) {
			out[0] = st.mode >= SSTV_MODES ? DL_ST_REFUSED : DL_ST_BAD_ARG;
			return 1u;
		}
		uint32_t room = (uint32_t)(cap - 5u) / 3u;
		n = n < room ? n : room;
		n = n < total - first ? n : total - first;
		out[0] = DL_ST_OK;
		put32(out + 1, st.serial);	// the PC starts again when it changes mid-picture
		uint8_t *p = out + 5;
		for (uint32_t i = 0; i < n; i++, p += 3) {
			uint32_t px = first + i;
			sstv_rgb((uint16_t)(px % SSTV_W), (uint16_t)(px / SSTV_W), &p[0], &p[1], &p[2]);
		}
		return 5u + 3u * n;
	}
	default:
		out[0] = DL_ST_BAD_ARG;
		return 1u;
	}
}
#else
size_t debuglink_cmd_sstv(const uint8_t *req, uint16_t len, uint8_t *out, size_t cap)
{
	(void)req;
	(void)len;
	(void)cap;
	out[0] = DL_ST_UNAVAILABLE;
	return 1u;
}
#endif
