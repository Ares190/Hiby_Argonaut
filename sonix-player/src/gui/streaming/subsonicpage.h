#ifndef SUBSONICPAGE_H
#define SUBSONICPAGE_H

#include <stdbool.h>

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// The Subsonic pages: the main one, sign-in, settings and one reused list.
void subsonicpage_init(gui_config_t *cfg);

// The main page, for the streaming grid.
extern lv_obj_t *subsonic_screen;

// Opens an album's track list from outside (the player's "show album").
bool subsonicpage_open_album(const char *album_id, const char *title);

#endif /* SUBSONICPAGE_H */
