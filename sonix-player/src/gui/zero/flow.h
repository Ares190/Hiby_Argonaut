#pragma once
#include "src/gui/shell/gui.h"
void flow_init(gui_config_t *cfg);
void flow_open(void);
// Borrowed player pixels; called on the UI thread, including before release.
void flow_cover_update(const lv_image_dsc_t *cover);
