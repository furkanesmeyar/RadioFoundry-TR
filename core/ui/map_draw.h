// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Copyright (c) 2026 Furkan Esmeyar TA1XF
// Drawing a map pack (core/map/map_pack.h) in the colors of the OpenStreetMap standard style (docs/spec/map.md 4)
#ifndef MAP_DRAW_H
#define MAP_DRAW_H

#include <stdint.h>
#include <stdbool.h>
#include "map/map_pack.h"
#include "gfx.h"

#define MAP_VIEW_ZOOM_MIN	3
#define MAP_VIEW_ZOOM_MAX	18

typedef struct {
	uint32_t cx, cy;	// the world point at the middle of the rectangle (map_world)
	uint8_t zoom;		// the world is 256 << zoom pixels wide
	int x, y, w, h;		// the rectangle on the screen
} map_view_t;

// The colors the screen draws its own marks in, matching the map
#define MAP_C_TEXT	RGB565(0x2B, 0x2B, 0x2B)
#define MAP_C_HALO	RGB565(0xFF, 0xFF, 0xFF)
#define MAP_C_ME	RGB565(0x2C, 0x7B, 0xE5)

// Draw what the pack has in the view: the areas, the lines, the roads and the names, clipped to the rectangle.
// False when the pack couldn't be read there (the rectangle then shows the background only)
bool map_draw(const map_pack_t *p, map_read_fn read, const map_view_t *v);
// Where a world point is on the screen; false when outside the rectangle
bool map_to_screen(const map_view_t *v, uint32_t wx, uint32_t wy, int *sx, int *sy);
// Whether a rectangle touches a name the last map_draw wrote (the screen's own labels keep off them)
bool map_label_hit(int x0, int y0, int x1, int y1);
// Text with a one-pixel halo, as the map's names are drawn (for the screen's own marks)
void map_text_halo(const font_t *f, int x, int y, const char *s, color_t fg, color_t halo);

#endif
