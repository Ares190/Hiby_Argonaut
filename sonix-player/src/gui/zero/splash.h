#ifndef SONIX_ZERO_SPLASH_H
#define SONIX_ZERO_SPLASH_H
#include "src/gui/shell/gui.h"
lv_obj_t *zero_splash_create(lv_obj_t *parent, gui_config_t *cfg);
void zero_splash_begin(gui_config_t *cfg);
void zero_splash_end(void);
#endif
