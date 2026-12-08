// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// Settings > Location > Clock (docs/spec/clock.md 5): the UTC date and time, typed by hand; the local time's offset
// from UTC; the local time; where the time came from.
//
// Date and time are typed like the fixed position: the digits fill "YYYY-MM-DD" or "HH:MM:SS" from the left, BACK
// takes the last one back, OK saves. A date's digits not typed keep the clock's; a time's are zeros, so "1 4 3 0" OK
// sets 14:30:00. The offset steps 15 minutes with Up / Down or the knob.
#include "config.h"
#if CONFIG_CLOCK
#include "ui_nav.h"
#include "ui_svc.h"
#include "fmt.h"
#include "i18n.h"
#include "clock/clock.h"

enum { CK_DATE, CK_TIME, CK_OFFSET, CK_LOCAL, CK_SOURCE, CK_COUNT };
#define CK_DIGITS_MAX	8u

static int8_t ck_edit = -1;		// the row being edited, -1 none
static uint8_t ck_n;			// digits typed
static char ck_digits[CK_DIGITS_MAX];
static int8_t ck_offset;		// the offset while it is edited

static uint8_t ck_total(int row) { return row == CK_DATE ? 8u : 6u; }

// The row's digits now: the clock's (a date with no clock: 2026-01-01), with the typed ones over them; a time's
// untyped digits are zeros once typing started
static void ck_fill(int row, char d[CK_DIGITS_MAX])
{
	uint32_t now = 0;
	clock_tm_t t = { .year = 2026, .month = 1, .day = 1 };
	if (clock_now(&now))
		clock_split(now, &t);
	uint32_t v = row == CK_DATE ? t.year * 10000u + t.month * 100u + t.day :
		     ck_n != 0 ? 0u : t.hour * 10000u + t.min * 100u + t.sec;
	for (int k = ck_total(row) - 1; k >= 0; k--, v /= 10u)
		d[k] = (char)('0' + v % 10u);
	for (uint8_t k = 0; k < ck_n; k++)
		d[k] = ck_digits[k];
}

static void ck_digits_text(sbuf_t *b, int row, const char d[CK_DIGITS_MAX], bool typing)
{
	for (uint8_t k = 0; k < ck_total(row); k++) {
		if (row == CK_DATE && (k == 4 || k == 6))
			sb_chr(b, '-');
		if (row == CK_TIME && (k == 2 || k == 4))
			sb_chr(b, ':');
		sb_chr(b, typing && k >= ck_n ? '_' : d[k]);
	}
}

static void ck_hms(sbuf_t *b, uint32_t s)
{
	clock_tm_t t;
	clock_split(s, &t);
	sb_u32(b, t.hour, 2);
	sb_chr(b, ':');
	sb_u32(b, t.min, 2);
	sb_chr(b, ':');
	sb_u32(b, t.sec, 2);
}

// "UTC", "UTC+3", "UTC-5:30"
static void ck_offset_text(sbuf_t *b, int q)
{
	sb_str(b, "UTC");
	if (q == 0)
		return;
	sb_chr(b, q < 0 ? '-' : '+');
	unsigned m = (unsigned)(q < 0 ? -q : q) * 15u;
	sb_u32(b, m / 60u, 1);
	if (m % 60u) {
		sb_chr(b, ':');
		sb_u32(b, m % 60u, 2);
	}
}

static int8_t ck_stored_offset(void) { return (int8_t)ui_svc_setting_get(UI_SET_UTC_OFFSET); }

static uint16_t ck_count(void) { return CK_COUNT; }

static void ck_item(uint16_t i, ui_item_t *it)
{
	static const tr_id_t names[] = {
		TRN(CLOCK_LABEL_DATE, "Date (UTC)"), TRN(CLOCK_LABEL_TIME, "Time (UTC)"),
		TRN(CLOCK_LABEL_OFFSET, "Time zone"), TRN(CLOCK_LABEL_LOCAL, "Local time"),
		TRN(CLOCK_LABEL_SOURCE, "Set by"),
	};
	str_copy(it->label, sizeof it->label, tr(names[i]));
	if (i <= CK_OFFSET)
		it->num = (char)('1' + i);
	sbuf_t b;
	sb_init(&b, it->value, sizeof it->value);
	uint32_t now = 0;
	bool set = clock_now(&now);
	if (ck_edit == (int)i) {
		it->flags |= UI_ITEM_EDIT;
		if (i == CK_OFFSET) {
			ck_offset_text(&b, ck_offset);
		} else {
			char d[CK_DIGITS_MAX];
			ck_fill((int)i, d);
			ck_digits_text(&b, (int)i, d, ck_n != 0);
		}
		return;
	}
	switch (i) {
	case CK_OFFSET:
		ck_offset_text(&b, ck_stored_offset());
		return;
	case CK_SOURCE: {
		static const tr_id_t src[] = {
			TRN(VALUE_NOT_SET, "Not set"), TRN(CLOCK_SOURCE_RTC, "Kept"),
			TRN(CLOCK_SOURCE_PC, "Computer"), TRX(WORD_GPS, "GPS"), TRN(CLOCK_SOURCE_MANUAL, "By hand"),
		};
		uint8_t s = clock_source();
		sb_str(&b, tr(src[s < sizeof src / sizeof src[0] ? s : 0]));
		return;
	}
	default:
		break;
	}
	if (!set) {
		sb_str(&b, TR(VALUE_NOT_SET, "Not set"));
		return;
	}
	if (i == CK_LOCAL) {
		ck_hms(&b, now + (uint32_t)(ck_stored_offset() * 900));
	} else {
		char d[CK_DIGITS_MAX];
		ck_fill((int)i, d);
		ck_digits_text(&b, (int)i, d, false);
	}
}

static void ck_save(int row)
{
	if (row == CK_OFFSET) {
		(void)ui_svc_setting_set(UI_SET_UTC_OFFSET, ck_offset);
		ck_edit = -1;
		return;
	}
	uint32_t now = 0;
	bool set = clock_now(&now);
	if (row == CK_TIME && !set) {
		ui_toast(TR(CLOCK_TOAST_DATE_FIRST, "Set the date first"));
		return;
	}
	char d[CK_DIGITS_MAX];
	ck_fill(row, d);
	unsigned v[3];
	for (int k = 0, j = 0; k < 3; k++) {
		unsigned w = row == CK_DATE && k == 0 ? 4u : 2u;
		v[k] = 0;
		for (unsigned x = 0; x < w; x++)
			v[k] = v[k] * 10u + (unsigned)(d[j++] - '0');
	}
	clock_tm_t t = { .year = 2026, .month = 1, .day = 1 };
	if (set)
		clock_split(now, &t);
	if (row == CK_DATE) {
		t.year = (uint16_t)v[0];
		t.month = (uint8_t)v[1];
		t.day = (uint8_t)v[2];
	} else {
		t.hour = (uint8_t)v[0];
		t.min = (uint8_t)v[1];
		t.sec = (uint8_t)v[2];
	}
	uint32_t s;
	if (!clock_join(&t, &s) || !clock_set(s, CLOCK_SRC_MANUAL)) {
		ui_toast(TR(CLOCK_TOAST_INVALID, "Not a valid date or time"));
		return;
	}
	ck_edit = -1;
}

static void ck_select(uint16_t i, bool hold)
{
	(void)hold;
	if (i > CK_OFFSET)
		return;			// shown, not set
	if (ck_edit == (int)i) {
		ck_save((int)i);
	} else {
		ck_edit = (int8_t)i;
		ck_n = 0;
		ck_offset = ck_stored_offset();
	}
	ui_dirty();
}

static bool ck_key(const input_event_t *ev)
{
	if (ck_edit < 0)
		return false;
	bool press = ev->gesture == GESTURE_PRESS || ev->gesture == GESTURE_LONG;
	if (ck_edit == CK_OFFSET) {
		int dir = 0;
		if ((ev->action == ACT_NAV_UP && press) || (ev->action == ACT_ENC_STEP && ev->gesture != GESTURE_UP &&
							     ev->value > 0))
			dir = 1;
		else if ((ev->action == ACT_NAV_DOWN && press) || (ev->action == ACT_ENC_STEP &&
								   ev->gesture != GESTURE_UP && ev->value < 0))
			dir = -1;
		if (dir != 0) {
			int q = ck_offset + dir;
			if (q >= UI_UTC_OFFSET_MIN && q <= UI_UTC_OFFSET_MAX)
				ck_offset = (int8_t)q;
			ui_dirty();
			return true;
		}
	} else if (ev->action >= ACT_DIGIT_0 && ev->action <= ACT_DIGIT_9 && press) {
		if (ck_n < ck_total(ck_edit))
			ck_digits[ck_n++] = (char)('0' + (ev->action - ACT_DIGIT_0));
		ui_dirty();
		return true;
	} else if (ev->action == ACT_NAV_UP || ev->action == ACT_NAV_DOWN || ev->action == ACT_ENC_STEP) {
		return true;		// the row stays while typing
	}
	if (ev->action == ACT_BACK && ev->gesture == GESTURE_PRESS) {
		if (ck_edit != CK_OFFSET && ck_n != 0)
			ck_n--;
		else
			ck_edit = -1;	// nothing typed: leave without a change
		ui_dirty();
		return true;
	}
	return false;			// OK: ck_select saves
}

static void ck_enter(void) { ck_edit = -1; }

const ui_scr_def_t ui_clock_screen = {
	.name = "clock", .flags = SF_LIST | SF_NUMBERED | SF_FIELD,
	.prefix = TRN(SET_ROW_CLOCK, "Clock"),
	.hint = TRN(HINT_OK_CHANGE_BACK, "OK change  Back"),
	.count = ck_count, .item = ck_item, .select = ck_select, .key = ck_key, .enter = ck_enter,
};
#endif
