#ifndef SUBSONICPAGE_H
#define SUBSONICPAGE_H

#include <stdbool.h>

#include "src/gui/shell/gui.h"
#include "src/gui/shell/tileset.h"

#include "lvgl/lvgl.h"

// The Subsonic pages: the main one, sign-in, settings and one reused list.
void subsonicpage_init(gui_config_t *cfg);

// The main page, for the streaming grid.
extern lv_obj_t *subsonic_screen;

// The home's tiles seen through the interface the arranging page works
// against, so Subsonic's page is arranged exactly like Música's.
extern const tileset_t subsonic_tileset;

// Opens an album's track list from outside (the player's "show album").
bool subsonicpage_open_album(const char *album_id, const char *title);

#endif /* SUBSONICPAGE_H */
