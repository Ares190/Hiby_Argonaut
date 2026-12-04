#include "splash.h"
#include "widgets.h"
#include "design.h"
#include "src/gui/shell/theme.h"
#include "src/gui/fonts/fonts.h"

static lv_obj_t *boot_overlay;

lv_obj_t *zero_splash_create(lv_obj_t *parent,gui_config_t *cfg) {
 lv_obj_t *root=lv_obj_create(parent);
 lv_obj_remove_style_all(root);
 lv_obj_set_size(root,cfg->screen_width,cfg->screen_height);
 lv_obj_set_pos(root,0,0);
 theme_zero_style(root,LV_STYLE_BG_COLOR,ZERO_BLACK,0);
 lv_obj_set_style_bg_opa(root,LV_OPA_COVER,0);
 lv_obj_set_scrollable(root,false);
 lv_obj_set_clickable(root,true);
 zero_art(root,ZERO_ART_SPLASH,cfg->screen_width,cfg->screen_height);
 lv_obj_t *subtitle=lv_label_create(root);
 lv_label_set_text(subtitle,"PERSONAL AUDIO SYSTEM");
 lv_obj_set_style_text_font(subtitle,&font_ui_14,0);
 lv_obj_set_style_text_letter_space(subtitle,2,0);
 theme_zero_style(subtitle,LV_STYLE_TEXT_COLOR,ZERO_GREY,0);
 lv_obj_align(subtitle,LV_ALIGN_BOTTOM_MID,0,-42);
 return root;
}
void zero_splash_begin(gui_config_t *cfg) {
 if(!theme_is_zero() || boot_overlay)return;
 boot_overlay=zero_splash_create(lv_layer_sys(),cfg);
 // Paint once, before the screen tree is constructed. No artificial boot
 // delay, animation loop, image decoder or persistent full-screen buffer.
 lv_refr_now(NULL);
}
void zero_splash_end(void) {
 if(!boot_overlay)return;
 lv_obj_delete(boot_overlay);boot_overlay=NULL;
}
