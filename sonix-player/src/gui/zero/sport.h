#ifndef SONIX_ZERO_SPORT_H
#define SONIX_ZERO_SPORT_H
#include "src/gui/shell/gui.h"
void sport_init(gui_config_t *cfg);
void sport_open(void);
bool sport_is_visible(void);
// Leaves Sport for the page it was opened from, for a switch to another view.
void sport_close(void);
#endif
