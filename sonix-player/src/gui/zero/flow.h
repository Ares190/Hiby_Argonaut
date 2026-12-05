#pragma once
#include <stdbool.h>
#include "src/gui/shell/gui.h"
void flow_init(gui_config_t *cfg);
void flow_open(void);
// Borrowed player pixels; called on the UI thread, including before release.
void flow_cover_update(const lv_image_dsc_t *cover);
// True while FLOW is the page on screen: the menu and the lyrics search ask.
bool flow_is_visible(void);
// Brings the words tab up, for a search started from the menu over FLOW.
void flow_lyrics_show(void);
// Leaves FLOW for the page it was opened from, for a switch to another view.
void flow_close(void);
