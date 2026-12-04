#include "home_settings.h"
#include "home_menu.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static lv_obj_t *page,*picker,*counter,*slots[ZERO_HOME_MAX],*add_row;
static lv_obj_t *choices[ZERO_HOME_OPTION_COUNT],*choice_values[ZERO_HOME_OPTION_COUNT];
static lv_obj_t *up_row,*down_row,*remove_row;
static int selected;
static bool dragged(void){return switcher_back_drag_active() || player_sheet_drag_active();}
static void refresh_page(void) {
 int count=zero_home_menu_count();
 lv_label_set_text_fmt(counter,"%d / %d",count,ZERO_HOME_MAX);
 for(int i=0;i<ZERO_HOME_MAX;i++) {
  lv_obj_set_hidden(slots[i],i>=count);
  if(i<count)lv_label_set_text_fmt(settingsrow_name_label(slots[i]),"%02d · %s",i+1,tr(zero_home_menu_tag(zero_home_menu_at(i))));
 }
 lv_obj_set_hidden(add_row,count>=ZERO_HOME_MAX);
}
static void shown(lv_event_t *e){(void)e;refresh_page();}
static void open_page(lv_event_t *e){(void)e;if(!dragged())switch_screen(page);}
static void pick_open(lv_event_t *e) {
 if(dragged())return;
 int count=zero_home_menu_count();selected=(int)(intptr_t)lv_event_get_user_data(e);
 if(selected<0)selected=count;
 if(selected>count || selected>=ZERO_HOME_MAX)return;
 for(int i=0;i<ZERO_HOME_OPTION_COUNT;i++) {
  bool already=false;for(int j=0;j<count;j++)if(zero_home_menu_at(j)==(zero_home_item_t)i)already=true;
  lv_obj_set_hidden(choices[i],selected==count && already);
  lv_label_set_text(choice_values[i],selected<count && zero_home_menu_at(selected)==(zero_home_item_t)i?"✓":"");
 }
 lv_obj_set_hidden(up_row,selected<=0 || selected>=count);
 lv_obj_set_hidden(down_row,selected>=count-1);
 lv_obj_set_hidden(remove_row,selected>=count);
 switch_screen(picker);
}
static void choose(lv_event_t *e) {
 if(dragged())return;
 if(zero_home_menu_set(selected,(zero_home_item_t)(intptr_t)lv_event_get_user_data(e)))switch_screen(page);
}
static void move(lv_event_t *e) {
 if(dragged())return;
 int delta=(int)(intptr_t)lv_event_get_user_data(e);
 if(zero_home_menu_move(selected,selected+delta))switch_screen(page);
}
static void remove_item(lv_event_t *e){(void)e;if(!dragged() && zero_home_menu_remove(selected))switch_screen(page);}
static void reset(lv_event_t *e){(void)e;if(!dragged()){zero_home_menu_reset();refresh_page();}}
static lv_obj_t *note(lv_obj_t *parent,const char *value) {
 lv_obj_t *label=lv_label_create(parent);lv_obj_set_width(label,lv_pct(100));
 lv_label_set_text(label,value);lv_label_set_long_mode(label,LV_LABEL_LONG_WRAP);
 lv_obj_add_style(label,&theme_style_text_dim,0);lv_obj_set_style_text_font(label,&font_ui_18,0);return label;
}
void zero_home_settings_add(lv_obj_t *parent,gui_config_t *cfg) {
 if(!page) {
  page=lv_obj_create(NULL);lv_obj_add_style(page,&theme_style_screen,0);
  lv_obj_t *body=settingsrow_page(page,cfg,"zero_home_title");
  note(body,tr("zero_home_hint"));
  counter=note(body,"");
  for(int i=0;i<ZERO_HOME_MAX;i++) {
   slots[i]=settingsrow_add(body,"",NULL,pick_open,(void *)(intptr_t)i);settingsrow_name_lines(slots[i],2);lv_obj_set_height(slots[i],84);
  }
  add_row=settingsrow_action(body,"zero_home_add",pick_open,(void *)(intptr_t)-1);
  settingsrow_action(body,"zero_home_reset",reset,NULL);
  lv_obj_add_event_cb(page,shown,LV_EVENT_SCREEN_LOADED,NULL);switcher_attach_back_gesture(page);
  picker=lv_obj_create(NULL);lv_obj_add_style(picker,&theme_style_screen,0);
  lv_obj_t *options=settingsrow_page(picker,cfg,"zero_home_choose");
  note(options,tr("zero_home_swap_hint"));
  for(int i=0;i<ZERO_HOME_OPTION_COUNT;i++) {
   choices[i]=settingsrow_add(options,zero_home_menu_tag((zero_home_item_t)i),&choice_values[i],choose,(void *)(intptr_t)i);
   settingsrow_name_lines(choices[i],2);
  }
  up_row=settingsrow_action(options,"zero_home_up",move,(void *)(intptr_t)-1);
  down_row=settingsrow_action(options,"zero_home_down",move,(void *)(intptr_t)1);
  remove_row=settingsrow_action(options,"zero_home_remove",remove_item,NULL);
  switcher_attach_back_gesture(picker);refresh_page();
 }
 settingsrow_add(parent,"zero_home_title",NULL,open_page,NULL);
}
