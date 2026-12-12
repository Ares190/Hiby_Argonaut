#include "widgets.h"
#include "design.h"
#include "dotfont.h"
#include "weather.h"
#include "home_menu.h"
#include "src/gui/library/music.h"
#include "src/gui/bluetooth/btsettings.h"
#include "src/gui/wireless/wifisettings.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/library/playlistpage.h"
#include "src/gui/streaming/subsonicpage.h"
#include "src/system/core/lang.h"
#include <stdint.h>
#include <stdlib.h>

/* Hundreds of dots are draw primitives in one object, never hundreds of
 * widgets. Repaint only when LVGL invalidates the object. */
typedef struct { lv_layer_t *layer; int x,y; } ink_ctx_t;
static void dot(void *v,int x,int y,int d,uint32_t color) {
 ink_ctx_t *c=v;
 lv_draw_rect_dsc_t s; lv_draw_rect_dsc_init(&s);
 s.bg_color=theme_zero_color(color); s.bg_opa=LV_OPA_COVER; s.radius=LV_RADIUS_CIRCLE;
 lv_area_t a={c->x+x,c->y+y,c->x+x+d-1,c->y+y+d-1};
 lv_draw_rect(c->layer,&s,&a);
}
static void line(void *v,int x1,int y1,int x2,int y2,int w,uint32_t color) {
 ink_ctx_t *c=v;
 lv_draw_line_dsc_t s; lv_draw_line_dsc_init(&s);
 s.color=theme_zero_color(color); s.width=w;
 s.p1.x=c->x+x1; s.p1.y=c->y+y1; s.p2.x=c->x+x2; s.p2.y=c->y+y2;
 lv_draw_line(c->layer,&s);
}
static void draw(lv_event_t *e) {
 lv_obj_t *o=lv_event_get_target(e); lv_area_t a; lv_obj_get_coords(o,&a);
 ink_ctx_t c={lv_event_get_layer(e),a.x1,a.y1}; zero_ink_t ink={&c,dot,line};
 int mode=(int)(intptr_t)lv_event_get_user_data(e);
 /* The ink the caller asked for, if it asked: zero_art_set_role() parks one
  * of the ZERO_* roles in the object's own user data. 0 means "the usual one
  * for this drawing", which is what every call before that wanted. */
 uint32_t role=(uint32_t)(intptr_t)lv_obj_get_user_data(o);
 if(mode==ZERO_ART_SPLASH) zero_splash_graphic(&ink,lv_obj_get_width(o),lv_obj_get_height(o));
 else if(mode<6 || mode>=ZERO_ICON_MUSIC_BASE) {
  zero_icon(&ink,mode,4,4,role ? role : (mode==ZERO_ICON_MUSIC_BASE+6 ? ZERO_RED : ZERO_WHITE));
 }
 else if(mode==ZERO_ART_LIBRARY) zero_dot_text(&ink,0,0,"ZERO",3,ZERO_GREY);
 else if(mode==6) {zero_dot_text(&ink,0,0,"SONIX",5,ZERO_WHITE); zero_dot_text(&ink,0,45,"ZERO",5,ZERO_WHITE);}
 else if(mode==8) {
  for(int x=0;x<18;x++) line(&c,x,1+x*3/4,x,27-x*3/4,1,ZERO_RED);
 }
 else if(mode==7) zero_record(&ink,lv_obj_get_width(o)/2,lv_obj_get_height(o)/2,lv_obj_get_width(o)/2-52);
}
lv_obj_t *zero_art(lv_obj_t *parent,int mode,int w,int h) {
 lv_obj_t *o=lv_obj_create(parent); lv_obj_remove_style_all(o); lv_obj_set_size(o,w,h);
 lv_obj_set_clickable(o,false); lv_obj_set_scrollable(o,false);
 lv_obj_add_event_cb(o,draw,LV_EVENT_DRAW_MAIN,(void *)(intptr_t)mode); return o;
}
void zero_art_set_role(lv_obj_t *o,uint32_t role) {
 if(!o) return;
 lv_obj_set_user_data(o,(void *)(intptr_t)role);
 lv_obj_invalidate(o);
}
static lv_obj_t *label(lv_obj_t *p,const char *s,int x,int y,const lv_font_t *font,uint32_t color) {
 lv_obj_t *o=lv_label_create(p); lv_label_set_text(o,s); lv_obj_set_pos(o,x,y);
 lv_obj_set_style_text_font(o,font,0); theme_zero_style(o,LV_STYLE_TEXT_COLOR,color,0); return o;
}
static void open_player(lv_event_t *e) { if(!player_sheet_drag_active()) player_sheet_open(true); (void)e; }
lv_obj_t *zero_action_pill_create(lv_obj_t *parent,int screen_width,int y,const char *caption_text,lv_event_cb_t on_click) {
 lv_obj_t *b=lv_button_create(parent);lv_obj_remove_style_all(b);lv_obj_set_style_bg_opa(b,LV_OPA_COVER,0);lv_obj_set_pos(b,24,y);
 lv_obj_set_size(b,screen_width-48,76);lv_obj_set_style_radius(b,38,0);
 theme_zero_style(b,LV_STYLE_BG_COLOR,ZERO_WHITE,0);
 theme_zero_style(b,LV_STYLE_BG_COLOR,ZERO_INVERSE_PRESSED,LV_STATE_PRESSED);
 lv_obj_set_style_border_width(b,0,0);lv_obj_set_style_shadow_width(b,0,0);
 lv_obj_set_style_pad_all(b,0,0);lv_obj_set_scrollable(b,false);lv_obj_set_event_bubble(b,true);
 lv_obj_t *caption=label(b,caption_text,28,21,&zero_font_dot,ZERO_BLACK);
 lv_obj_set_width(caption,screen_width-160);lv_label_set_long_mode(caption,LV_LABEL_LONG_DOT);
 lv_obj_t *play=zero_art(b,8,24,30);lv_obj_align(play,LV_ALIGN_RIGHT_MID,-32,0);
 lv_obj_add_event_cb(b,on_click,LV_EVENT_CLICKED,NULL);
 return b;
}
typedef struct home_view home_view_t;
typedef struct {home_view_t *view;int position;} home_button_t;
struct home_view {
 lv_obj_t *root,*screen,*targets[6],*settings;
 lv_obj_t *buttons[ZERO_HOME_MAX],*icons[ZERO_HOME_MAX],*names[ZERO_HOME_MAX];
 home_button_t handlers[ZERO_HOME_MAX];
 home_view_t *next;
};
static home_view_t *home_views;
static void home_open_settings(lv_event_t *e) {
 if(player_sheet_drag_active() || switcher_back_drag_active())return;
 home_view_t *v=lv_event_get_user_data(e);if(v->targets[5])switch_screen(v->targets[5]);
}
static void home_open_item(lv_event_t *e) {
 if(player_sheet_drag_active() || switcher_back_drag_active())return;
 home_button_t *b=lv_event_get_user_data(e);home_view_t *v=b->view;
 zero_home_item_t item=zero_home_menu_at(b->position);lv_obj_t *target=NULL;
 switch(item) {
 case ZERO_HOME_MUSIC:target=v->targets[0];break;
 case ZERO_HOME_PLAYLISTS:music_open_tile(MUSIC_TILE_PLAYLISTS);return;
 case ZERO_HOME_WIRELESS:target=v->targets[2];break;
 case ZERO_HOME_AUDIOBOOKS:target=v->targets[3];break;
 case ZERO_HOME_MORE:target=v->targets[4];break;
 case ZERO_HOME_SETTINGS:target=v->targets[5];break;
 case ZERO_HOME_STREAMING:target=v->targets[1];break;
 case ZERO_HOME_BLUETOOTH:target=btsettings_screen;break;
 case ZERO_HOME_WIFI:target=wifisettings_screen;break;
 case ZERO_HOME_ALL_TRACKS:music_open_tile(MUSIC_TILE_ALL);return;
 case ZERO_HOME_ALBUMS:music_open_tile(MUSIC_TILE_ALBUMS);return;
 case ZERO_HOME_ARTISTS:music_open_tile(MUSIC_TILE_ARTISTS);return;
 case ZERO_HOME_FAVOURITES:music_open_tile(MUSIC_TILE_FAVOURITES);return;
 case ZERO_HOME_FOLDERS:music_open_tile(MUSIC_TILE_BROWSE);return;
 case ZERO_HOME_ALBUM_ARTISTS:music_open_tile(MUSIC_TILE_ALBUM_ARTISTS);return;
 case ZERO_HOME_GENRES:music_open_tile(MUSIC_TILE_GENRES);return;
 case ZERO_HOME_YEARS:music_open_tile(MUSIC_TILE_YEARS);return;
 case ZERO_HOME_MOST_PLAYED:music_open_tile(MUSIC_TILE_MOST_PLAYED);return;
 case ZERO_HOME_SUBSONIC:target=subsonic_screen;break;
 default:return;
 }
 if(target)switch_screen(target);
}
static void home_repaint(home_view_t *v) {
 int count=zero_home_menu_count();bool has_settings=false;
 for(int i=0;i<ZERO_HOME_MAX;i++) {
  lv_obj_set_hidden(v->buttons[i],i>=count);if(i>=count)continue;
  zero_home_item_t item=zero_home_menu_at(i);const char *tag=zero_home_menu_tag(item);
  if(item==ZERO_HOME_SETTINGS)has_settings=true;
  lv_label_set_text(v->names[i],tr(tag));
  lv_obj_remove_event_cb(v->icons[i],draw);
  lv_obj_add_event_cb(v->icons[i],draw,LV_EVENT_DRAW_MAIN,(void *)(intptr_t)zero_menu_mode(tag));
  lv_obj_invalidate(v->icons[i]);
 }
 lv_obj_set_hidden(v->settings,has_settings);
}
static void home_repaint_all(void){for(home_view_t *v=home_views;v;v=v->next)home_repaint(v);}
static void home_shown(lv_event_t *e){home_repaint(lv_event_get_user_data(e));}
static void home_deleted(lv_event_t *e) {
 home_view_t *v=lv_event_get_user_data(e),**link=&home_views;
 lv_obj_remove_event_cb_with_user_data(v->screen,home_shown,v);
 while(*link && *link!=v)link=&(*link)->next;
 if(*link)*link=v->next;free(v);
}
lv_obj_t *zero_home_create(lv_obj_t *screen,gui_config_t *cfg,lv_obj_t **targets[]) {
 lv_obj_t *root=lv_obj_create(screen);lv_obj_remove_style_all(root);
 lv_obj_set_size(root,cfg->screen_width,cfg->screen_height-cfg->top_bar_height);
 lv_obj_set_pos(root,0,cfg->top_bar_height);lv_obj_set_scrollable(root,false);
 zero_weather_home(root,cfg);
 home_view_t *v=calloc(1,sizeof(*v));LV_ASSERT_MALLOC(v);if(!v)return root;
 v->root=root;v->screen=screen;for(int i=0;i<6;i++)v->targets[i]=*targets[i];
 for(int i=0;i<ZERO_HOME_MAX;i++) {
  zero_rect_t r=zero_tile_rect(cfg->screen_width,cfg->screen_height,cfg->top_bar_height,i);
  lv_obj_t *b=lv_button_create(root);lv_obj_remove_style_all(b);lv_obj_set_style_bg_opa(b,LV_OPA_COVER,0);lv_obj_set_pos(b,r.x,r.y-cfg->top_bar_height);lv_obj_set_size(b,r.w,r.h);
  theme_zero_style(b,LV_STYLE_BG_COLOR,ZERO_SURFACE,0);theme_zero_style(b,LV_STYLE_BG_COLOR,ZERO_PRESSED,LV_STATE_PRESSED);
  lv_obj_set_style_border_width(b,1,0);theme_zero_style(b,LV_STYLE_BORDER_COLOR,ZERO_BORDER,0);
  lv_obj_set_style_radius(b,18,0);lv_obj_set_style_pad_all(b,0,0);lv_obj_set_scrollable(b,false);lv_obj_set_event_bubble(b,true);
  v->buttons[i]=b;v->handlers[i]=(home_button_t){v,i};
  lv_obj_add_event_cb(b,home_open_item,LV_EVENT_CLICKED,&v->handlers[i]);
  v->icons[i]=zero_art(b,0,48,48);lv_obj_set_pos(v->icons[i],18,14);
  v->names[i]=label(b,"",18,r.h-48,&font_ui_24,ZERO_WHITE);
  lv_obj_set_width(v->names[i],r.w-36);lv_obj_set_height(v->names[i],lv_font_get_line_height(&font_ui_24));
  lv_label_set_long_mode(v->names[i],LV_LABEL_LONG_DOT);lv_obj_align(v->names[i],LV_ALIGN_BOTTOM_LEFT,18,-18);
  char n[4];lv_snprintf(n,sizeof(n),"%02d",i+1);label(b,n,r.w-44,14,&font_ui_14,ZERO_GREY);
 }
 zero_action_pill_create(root,cfg->screen_width,cfg->screen_height-cfg->top_bar_height-100,tr("queue_now_playing"),open_player);
 v->settings=lv_button_create(root);lv_obj_remove_style_all(v->settings);lv_obj_set_size(v->settings,48,48);
 lv_obj_set_pos(v->settings,cfg->screen_width-72,78);lv_obj_set_scrollable(v->settings,false);
 theme_zero_style(v->settings,LV_STYLE_BG_COLOR,ZERO_PRESSED,LV_STATE_PRESSED);
 lv_obj_set_style_bg_opa(v->settings,LV_OPA_COVER,LV_STATE_PRESSED);lv_obj_set_style_radius(v->settings,12,0);
 lv_obj_t *gear=zero_art(v->settings,5,40,40);lv_obj_center(gear);
 lv_obj_add_event_cb(v->settings,home_open_settings,LV_EVENT_CLICKED,v);
 v->next=home_views;home_views=v;zero_home_menu_on_change(home_repaint_all);
 lv_obj_add_event_cb(screen,home_shown,LV_EVENT_SCREEN_LOADED,v);lv_obj_add_event_cb(root,home_deleted,LV_EVENT_DELETE,v);
 home_repaint(v);player_sheet_attach_drag(root,true);switcher_attach_back_gesture(root);return root;
}
