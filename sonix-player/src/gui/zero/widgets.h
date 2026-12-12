#ifndef SONIX_ZERO_WIDGETS_H
#define SONIX_ZERO_WIDGETS_H
#include "src/gui/shell/gui.h"
/* Vector objects: 0..5 home icons, 6 wordmark, 7 record, 8 play;
 * further IDs are declared in design.h. */
lv_obj_t *zero_art(lv_obj_t *parent, int mode, int width, int height);
void zero_art_set_role(lv_obj_t *o,uint32_t role);
// Shared footer for Home and Sport.
lv_obj_t *zero_action_pill_create(lv_obj_t *parent, int screen_width, int y, const char *caption_text, lv_event_cb_t on_click);
lv_obj_t *zero_home_create(lv_obj_t *screen, gui_config_t *cfg, lv_obj_t **targets[]);
#endif
