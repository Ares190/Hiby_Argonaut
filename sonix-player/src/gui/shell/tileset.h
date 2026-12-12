#pragma once

#include "lvgl/lvgl.h"

// What the page that arranges tiles needs to know about one page's tiles: how
// many there are, the two lists -- the ones showing and the ones left out --
// and the picture and name of each. Música and Subsonic both have a home of
// tiles the reader may reorder, and both are arranged through the same page by
// handing it one of these.
//
// A tile is just a number to this: what the number means is the page's own.
typedef struct {
	int count;
	int (*in_use_count)(void);
	int (*in_use_at)(int position);
	int (*hidden_count)(void);
	int (*hidden_at)(int position);
	// Puts a tile at `position` among the ones showing, from wherever it was.
	void (*move_in_use)(int tile, int position);
	// Takes a tile off the page to `position` among the ones left out. False,
	// and nothing moved, when it is the last tile on the page: one stays.
	bool (*move_hidden)(int tile, int position);
	// The tile's name (a translation tag) and its picture.
	const char *(*tag)(int tile);
	const lv_image_dsc_t *(*icon)(int tile);
} tileset_t;
