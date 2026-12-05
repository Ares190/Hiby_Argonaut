#include "sport.h"
#include "design.h"
#include "src/gui/shell/theme.h"
#include "dotfont.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/system/core/lang.h"
#include "src/system/device/power.h"
#include "src/system/playback/device_state.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* A second control surface over existing playback, not a second player.
 * No seek gestures, artwork decoding, screen-on lock or workout sensors. */
static lv_obj_t *screen, *title, *artist, *time_label, *total_label;
static lv_obj_t *progress, *play_icon, *prev_btn, *next_btn;
static lv_timer_t *timer;
static lv_obj_t *mode_button, *mode_icon, *more_button, *more_icon;
#define PROGRESS_DOTS 48
#define PROGRESS_SIZE 136
#define PROGRESS_RADIUS 66
static int progress_dots;

static void draw_progress(lv_event_t *e) {
 lv_area_t a;lv_obj_get_coords(lv_event_get_target(e),&a);
 lv_layer_t *layer=lv_event_get_layer(e);
 lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);
 d.bg_opa=LV_OPA_COVER;d.radius=LV_RADIUS_CIRCLE;
 for(int i=0;i<PROGRESS_DOTS;i++) {
  double angle=-1.57079632679+i*6.28318530718/PROGRESS_DOTS;
  int x=a.x1+PROGRESS_SIZE/2+(int)lround(cos(angle)*PROGRESS_RADIUS);
  int y=a.y1+PROGRESS_SIZE/2+(int)lround(sin(angle)*PROGRESS_RADIUS);
  d.bg_color=theme_zero_color(i<progress_dots ? ZERO_RED : ZERO_TRACK);
  lv_area_t dot={x-1,y-1,x+1,y+1};lv_draw_rect(layer,&d,&dot);
 }
}

static void set_text(lv_obj_t *label,const char *text) {
 if(strcmp(lv_label_get_text(label),text)!=0) lv_label_set_text(label,text);
}
static void clock_text(char *out,size_t cap,double secs) {
 int t=isfinite(secs) && secs>0 ? (int)fmin(secs,359999) : 0;
 if(t>=3600) snprintf(out,cap,"%d:%02d:%02d",t/3600,t/60%60,t%60);
 else snprintf(out,cap,"%d:%02d",t/60,t%60);
}
static void refresh(void) {
 if(!screen || lv_screen_active()!=screen || !power_screen_is_on()) return;
 player_aux_refresh(mode_button,mode_icon,more_button,more_icon);
 device_state_t state;
 device_state_get(&state);
 lv_obj_set_style_text_font(time_label,state.live?&font_ui_36_bold:&font_ui_64_bold,0);
 const char *name=state.metadata.title;
 if(!name[0]) {
  const char *base=strrchr(state.current_file,'/');
  name=base?base+1:state.current_file;
 }
 if(!name[0]) name=tr("player_no_track_loaded");
 set_text(title,name);
 set_text(artist,metadata_shown_artist(&state.metadata));
 const lv_image_dsc_t *mark=state.live && state.status==AUDIO_STATUS_PLAYING ? &icon_stop :
  state.status==AUDIO_STATUS_PLAYING ? &icon_pause : &icon_play;
 if(lv_image_get_src(play_icon)!=mark) lv_image_set_src(play_icon,mark);
 /* The player owns whether prev/next mean seek or a queue transition, and
  * handles radio, books and single-file sources through the same callbacks. */
 bool loaded=state.current_file[0] || state.live;
 lv_obj_t *buttons[]={prev_btn,next_btn};
 for(size_t i=0;i<sizeof(buttons)/sizeof(buttons[0]);i++) {
  if(loaded && !state.live) lv_obj_remove_state(buttons[i],LV_STATE_DISABLED);
  else lv_obj_add_state(buttons[i],LV_STATE_DISABLED);
 }
 bool timed=!state.live && isfinite(state.progress_total_secs) && state.progress_total_secs>0;
 lv_obj_set_hidden(progress,!timed);
 if(state.live) { set_text(time_label,tr("zero_live_badge"));set_text(total_label,tr("zero_on_air")); }
 else {
  char elapsed[24],total[24],both[64];
  clock_text(elapsed,sizeof(elapsed),state.progress_current_secs);
  clock_text(total,sizeof(total),state.progress_total_secs);
  snprintf(both,sizeof(both),"/ %s",total);
  set_text(time_label,elapsed);set_text(total_label,both);
 }
 if(timed) {
  double fraction=state.progress_current_secs/state.progress_total_secs;
  if(!isfinite(fraction)) fraction=0;
  int value=(int)(fmax(0,fmin(1,fraction))*PROGRESS_DOTS);
  if(progress_dots!=value){progress_dots=value;lv_obj_invalidate(progress);}
 }
}
static void tick(lv_timer_t *t) { (void)t; refresh(); }
static void shown(lv_event_t *e) { (void)e; back_btn_hide_on_screen(screen,true); refresh(); lv_timer_resume(timer); }
static void hidden(lv_event_t *e) { (void)e; back_btn_hide_on_screen(screen,false); lv_timer_pause(timer); }
static void transport(lv_event_t *e) {
 if(switcher_back_drag_active()) return;
 intptr_t action=(intptr_t)lv_event_get_user_data(e);
 if(action<0) player_screen_prev();
 else if(action>0) player_screen_next();
 else player_key_play_pause();
 refresh();
}
static void mode_cb(lv_event_t *e) {
 player_aux_mode_event(e);
 refresh();
}
static void more_cb(lv_event_t *e) { player_aux_more_event(e); }
static lv_obj_t *text(lv_obj_t *parent,const char *value,int x,int y,int w,const lv_font_t *font,uint32_t color) {
 lv_obj_t *label=lv_label_create(parent); lv_label_set_text(label,value);
 lv_obj_set_pos(label,x,y); lv_obj_set_width(label,w);
 lv_obj_set_style_text_font(label,font,0);
 theme_zero_style(label,LV_STYLE_TEXT_COLOR,color,0);
 return label;
}
static lv_obj_t *button(int x,int y,int w,int h,uint32_t bg) {
 lv_obj_t *b=lv_button_create(screen);lv_obj_remove_style_all(b);lv_obj_set_style_bg_opa(b,LV_OPA_COVER,0); lv_obj_set_pos(b,x,y); lv_obj_set_size(b,w,h);
 theme_zero_style(b,LV_STYLE_BG_COLOR,bg,0);
 theme_zero_style(b,LV_STYLE_BG_COLOR,ZERO_PRESSED,LV_STATE_PRESSED);
 lv_obj_set_style_radius(b,h/2,0); lv_obj_set_style_shadow_width(b,0,0);
 lv_obj_set_style_pad_all(b,0,0);
 lv_obj_set_style_opa(b,LV_OPA_40,LV_STATE_DISABLED);
 lv_obj_set_event_bubble(b,true);
 return b;
}
static lv_obj_t *glyph(lv_obj_t *b,const lv_image_dsc_t *src) {
 lv_obj_t *i=lv_image_create(b); lv_image_set_src(i,src);
 theme_zero_style(i,LV_STYLE_IMAGE_RECOLOR,ZERO_WHITE,0);
 lv_obj_set_style_image_recolor_opa(i,LV_OPA_COVER,0); lv_obj_center(i); return i;
}
void sport_init(gui_config_t *cfg) {
 if(screen) return;
 screen=lv_obj_create(NULL);
 theme_zero_style(screen,LV_STYLE_BG_COLOR,ZERO_BLACK,0);
 lv_obj_set_style_pad_all(screen,0,0); lv_obj_set_style_border_width(screen,0,0);
 lv_obj_set_scrollable(screen,false);
 lv_obj_t *back=button(cfg->screen_width-cfg->padding-56,cfg->top_bar_height+cfg->padding,56,56,ZERO_BLACK);
 glyph(back,&icon_chevron_left);
 lv_obj_add_event_cb(back,back_btn_cb,LV_EVENT_CLICKED,NULL);
 int top=cfg->top_bar_height+cfg->padding, w=cfg->screen_width-2*ZERO_MARGIN;
 title=text(screen,tr("player_no_track_loaded"),24,top+12,w-72,&font_ui_36_bold,ZERO_WHITE);
 lv_obj_set_height(title,84); lv_label_set_long_mode(title,LV_LABEL_LONG_DOT);
 artist=text(screen,"",24,top+104,w,&font_ui_24,ZERO_GREY);
 lv_obj_set_height(artist,38); lv_label_set_long_mode(artist,LV_LABEL_LONG_DOT);
 time_label=text(screen,"0:00",24,top+158,288,&font_ui_64_bold,ZERO_WHITE);
 total_label=text(screen,"/ 0:00",cfg->screen_width-170,top+190,146,&font_ui_24,ZERO_GREY);
 lv_obj_set_style_text_align(total_label,LV_TEXT_ALIGN_RIGHT,0);
 int row_center=cfg->screen_height-220;
 progress=lv_obj_create(screen);lv_obj_remove_style_all(progress);
 lv_obj_set_size(progress,PROGRESS_SIZE,PROGRESS_SIZE);
 lv_obj_set_pos(progress,(cfg->screen_width-PROGRESS_SIZE)/2,row_center-PROGRESS_SIZE/2);
 lv_obj_set_scrollable(progress,false);lv_obj_set_clickable(progress,false);
 lv_obj_add_event_cb(progress,draw_progress,LV_EVENT_DRAW_MAIN,NULL);
 lv_obj_t *play=button((cfg->screen_width-112)/2,row_center-56,112,112,ZERO_RED);
 play_icon=glyph(play,&icon_play);
 lv_obj_set_style_image_recolor(play_icon,lv_color_white(),0);
 lv_image_set_scale(play_icon,219);
 lv_obj_add_event_cb(play,transport,LV_EVENT_CLICKED,(void *)(intptr_t)0);
 prev_btn=button(cfg->screen_width/2-144,row_center-32,64,64,ZERO_SURFACE);
 lv_image_set_scale(glyph(prev_btn,&icon_skip_back),201);
 lv_obj_add_event_cb(prev_btn,transport,LV_EVENT_CLICKED,(void *)(intptr_t)-1);
 next_btn=button(cfg->screen_width/2+80,row_center-32,64,64,ZERO_SURFACE);
 lv_image_set_scale(glyph(next_btn,&icon_skip_forward),201);
 lv_obj_add_event_cb(next_btn,transport,LV_EVENT_CLICKED,(void *)(intptr_t)1);
 mode_button=button(24,row_center-24,48,48,ZERO_BLACK);
 mode_icon=glyph(mode_button,&icon_repeat_off);
 lv_image_set_scale(mode_icon,183);
 lv_obj_add_event_cb(mode_button,mode_cb,LV_EVENT_CLICKED,NULL);
 more_button=button(cfg->screen_width-72,row_center-24,48,48,ZERO_BLACK);
 more_icon=glyph(more_button,&icon_ellipsis_vertical);
 lv_image_set_scale(more_icon,183);
 lv_obj_add_event_cb(more_button,more_cb,LV_EVENT_CLICKED,NULL);
 lv_obj_t *motto=text(screen,"KEEP MOVING",24,cfg->screen_height-92,w,&zero_font_dot,ZERO_GREY);
 lv_obj_set_style_text_align(motto,LV_TEXT_ALIGN_CENTER,0);
 lv_obj_set_clickable(motto,false);lv_obj_set_event_bubble(motto,false);
 switcher_attach_back_gesture(screen);
 timer=lv_timer_create(tick,1000,NULL); lv_timer_pause(timer);
 lv_obj_add_event_cb(screen,shown,LV_EVENT_SCREEN_LOADED,NULL);
 lv_obj_add_event_cb(screen,hidden,LV_EVENT_SCREEN_UNLOADED,NULL);
}
bool sport_is_visible(void) { return screen && lv_screen_active() == screen; }

void sport_close(void) {
	if (sport_is_visible()) {
		back_btn_cb(NULL);
	}
}

void sport_open(void) {
 if(!screen || lv_screen_active()==screen) return;
 if(player_sheet_is_open()) player_sheet_close(false);
 switch_screen(screen);
}
