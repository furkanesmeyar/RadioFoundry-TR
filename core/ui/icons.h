// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// Menu icons (docs/spec/ui.md, list rows): 8 x 8 one-bit pictures beside the labels of the top menus (the hub, Tools,
// Settings), drawn in the row's text color so they follow the theme and the focus. Doubled on panels whose list font
// is 16 px or taller, left out where the rows are too short for them (under 10 px: the 128 x 64 class)
#ifndef UI_ICONS_H
#define UI_ICONS_H

#include <stdint.h>
#include "gfx.h"

enum {
	ICON_NONE,
	ICON_PHONE, ICON_PERSON, ICON_ENVELOPE, ICON_CLOCK, ICON_FOLDER, ICON_LIST, ICON_TOOL, ICON_GEAR,
	ICON_SCAN, ICON_PIN, ICON_WIFI, ICON_USB, ICON_REPEAT, ICON_ARROWS, ICON_PULSE, ICON_MAST, ICON_SATELLITE,
	ICON_DOWNLOAD, ICON_MAP,
	ICON_SPEAKER, ICON_SCREEN, ICON_MIC, ICON_LOCK, ICON_NETWORK, ICON_BATTERY, ICON_KEY, ICON_KEYLOCK, ICON_RADIO,
	ICON_NOTE, ICON_SLIDERS, ICON_SPECTRUM, ICON_PICTURE,
	// APRS symbols (Settings > APRS > Symbol)
	ICON_CAR, ICON_TRUCK, ICON_BIKE, ICON_HOUSE, ICON_TENT, ICON_BOAT, ICON_PLANE, ICON_BALLOON, ICON_CLOUD,
	ICON_COUNT
};

// The width an icon takes in a row of font f with the gap after it, 0 when f's rows are too short for icons
int ui_icon_width(const font_t *f);
// Its height (and width) in pixels for font f, 0 likewise
int ui_icon_size(const font_t *f);
// Draw icon id with its top-left corner at x, y, scaled for font f (ui_icon_width), in color c
void ui_icon_draw(uint8_t id, const font_t *f, int x, int y, color_t c);

#endif
