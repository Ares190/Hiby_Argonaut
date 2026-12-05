#include "flow.h"
#include "design.h"
#include "dotfont.h"
#include "widgets.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/lang.h"
#include "src/system/device/power.h"
#include "src/system/playback/device_state.h"
#include "src/system/playback/playlist.h"
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A queue view over existing playback. Eight reusable rows, no per-track
 * images or queue copy, and no calls into the decoder from this module. */
#define FLOW_POOL 8
#define FLOW_PITCH 80
static lv_obj_t *cover_frame,*cover_image,*cover_placeholder;
static lv_obj_t *screen,*title,*artist,*elapsed,*total,*seek,*play_icon;
static lv_obj_t *prev,*next,*mode,*mode_icon,*more,*more_icon;
static lv_obj_t *viewport,*body,*empty,*queue_caption;
static lv_timer_t *timer;
static int count=-1,current=-1;
static unsigned revision=UINT_MAX;
static bool scroll_guard,scrubbing;
typedef struct { lv_obj_t *button,*number,*label,*artist,*mark; int index; unsigned revision; } flow_row_t;
static flow_row_t rows[FLOW_POOL];
static int pressed_index=-1;
static unsigned pressed_revision;
static void caption(lv_obj_t *label,const char *text){if(strcmp(lv_label_get_text(label),text))lv_label_set_text(label,text);}
static void refresh(void);
/* Lyrics borrow the player's existing asynchronous result only during this
 * UI event. Labels copy eight visible lines; no second load or text arena. */
#define FLOW_LYRIC_POOL 8
static lv_obj_t *lyrics_view,*lyrics_body,*lyrics_note,*lyrics_tab;
static lv_obj_t *lyric_rows[FLOW_LYRIC_POOL];
static int lyric_indices[FLOW_LYRIC_POOL],*lyric_offsets,lyric_count,lyric_active=-1;
static unsigned lyric_revision=UINT_MAX;
static bool lyrics_mode,lyric_ready,lyric_auto_scroll;
static uint32_t lyric_user_until;
static int lyric_font_height;
static void lyrics_bind(void) {
 if(!lyrics_mode || !lyric_offsets)return;
 bool loaded;unsigned rev;const lyrics_t *words=player_lyrics_snapshot(&loaded,&rev);
 if(!loaded || !words || rev!=lyric_revision || words->count!=lyric_count)return;
 int y=lv_obj_get_scroll_y(lyrics_view),lo=0,hi=lyric_count;
 while(lo<hi){int mid=lo+(hi-lo)/2;if(lyric_offsets[mid+1]<=y)lo=mid+1;else hi=mid;}
 for(int i=0;i<FLOW_LYRIC_POOL;i++) {
  int line=lo+i;lv_obj_t *label=lyric_rows[i];
  if(line>=lyric_count){lv_obj_set_hidden(label,true);lyric_indices[i]=-1;continue;}
  if(lyric_indices[i]!=line) {
   lyric_indices[i]=line;lv_label_set_text(label,words->lines[line].text[0]?words->lines[line].text:" ");
   lv_obj_set_y(label,lyric_offsets[line]);lv_obj_set_height(label,lyric_offsets[line+1]-lyric_offsets[line]-16);
  }
  uint32_t role=words->synced && line==lyric_active?ZERO_RED:ZERO_WHITE;
  if(!lv_color_eq(lv_obj_get_style_text_color(label,0),theme_zero_color(role)))theme_zero_style(label,LV_STYLE_TEXT_COLOR,role,0);
  lv_opa_t opacity=words->synced && line!=lyric_active?LV_OPA_70:LV_OPA_COVER;
  if(lv_obj_get_style_text_opa(label,0)!=opacity)lv_obj_set_style_text_opa(label,opacity,0);
  lv_obj_set_hidden(label,false);
 }
}
static void lyrics_scroll(lv_event_t *e) {
 if(lv_event_get_code(e)==LV_EVENT_SCROLL_BEGIN && !lyric_auto_scroll)lyric_user_until=lv_tick_get()+6000;
 lyrics_bind();
}
static void lyrics_refresh(const device_state_t *state) {
 bool loaded;unsigned rev;const lyrics_t *words=player_lyrics_snapshot(&loaded,&rev);
 int n=words?words->count:0;
 int font_height=lv_font_get_line_height(&font_ui_24);
 if(rev!=lyric_revision || loaded!=lyric_ready || n!=lyric_count || font_height!=lyric_font_height) {
  free(lyric_offsets);lyric_offsets=NULL;lyric_revision=rev;lyric_ready=loaded;
  lyric_count=n;lyric_active=-1;lyric_user_until=0;lyric_font_height=font_height;
  for(int i=0;i<FLOW_LYRIC_POOL;i++){lyric_indices[i]=-1;lv_obj_set_hidden(lyric_rows[i],true);}
  if(loaded && n>0 && n<=4000) {
   lyric_offsets=calloc((size_t)n+1,sizeof(*lyric_offsets));
   if(lyric_offsets) {
    lv_obj_update_layout(lyrics_view);
    int width=lv_obj_get_width(lyrics_view);
    for(int i=0;i<n;i++) {
     lv_point_t size;lv_text_get_size(&size,words->lines[i].text,&font_ui_24,0,6,width,LV_TEXT_FLAG_NONE);
     int minimum=font_height>48?font_height:48;
     int height=size.y>minimum?size.y:minimum;
     lyric_offsets[i+1]=lyric_offsets[i]+height+16;
    }
   }
  }
  lv_obj_set_height(lyrics_body,lyric_offsets?lyric_offsets[n]:1);
  lyric_auto_scroll=true;lv_obj_scroll_to_y(lyrics_view,0,LV_ANIM_OFF);lyric_auto_scroll=false;
 }
 bool show_note=!lyric_offsets;
 lv_obj_set_hidden(lyrics_note,!show_note);
 if(show_note) {
  caption(lyrics_note,!loaded?tr("zero_lyrics_loading"):
   n>0?tr("zero_lyrics_error"):
   tr("zero_lyrics_missing"));
  return;
 }
 int active=words->synced?lyrics_line_at(words,(int32_t)fmin(fmax(state->progress_current_secs*1000,0),INT32_MAX)):-1;
 if(active!=lyric_active)lyric_active=active;
 if(words->synced && active>=0 && (!lyric_user_until || (int32_t)(lv_tick_get()-lyric_user_until)>=0)) {
  int target=lyric_offsets[active]-lv_obj_get_height(lyrics_view)/3;if(target<0)target=0;
  if(lv_obj_get_scroll_y(lyrics_view)!=target) {
   lyric_auto_scroll=true;lv_obj_scroll_to_y(lyrics_view,target,LV_ANIM_OFF);lyric_auto_scroll=false;
  }
 }
 lyrics_bind();
}
static void content_pick(lv_event_t *e) {
 if(switcher_back_drag_active() || player_sheet_drag_active())return;
 lyrics_mode=(intptr_t)lv_event_get_user_data(e)!=0;
 refresh();
}

static void clock_text(char *s,size_t cap,double value) {
 int t=isfinite(value) && value>0 ? (int)fmin(value,359999) : 0;
 if(t>=3600)snprintf(s,cap,"%d:%02d:%02d",t/3600,t/60%60,t%60);
 else snprintf(s,cap,"%d:%02d",t/60,t%60);
}
static void row_mark(flow_row_t *r) {
 bool active=r->index==current;
 lv_obj_set_hidden(r->mark,!active);
 lv_color_t color=theme_zero_color(active?ZERO_RED:ZERO_WHITE);
 if(!lv_color_eq(lv_obj_get_style_text_color(r->label,0),color))theme_zero_style(r->label,LV_STYLE_TEXT_COLOR,active?ZERO_RED:ZERO_WHITE,0);
}
static void bind_rows(void) {
 int first=lv_obj_get_scroll_y(viewport)/FLOW_PITCH;
 if(first<0)first=0;
 for(int i=0;i<FLOW_POOL;i++) {
  flow_row_t *r=&rows[i];int index=first+i;
  if(index>=count){lv_obj_set_hidden(r->button,true);r->index=-1;continue;}
  if(r->index!=index || r->revision!=revision) {
   r->index=index;r->revision=revision;
   char path[512],name[256],performer[256];name[0]='\0';performer[0]='\0';
   if(playlist_path_at(index,path,sizeof(path))) {
    if(!library_track_names(path,name,sizeof(name),performer,sizeof(performer))) {
     // Same local-tag fallback as the existing queue, only on row bind.
     song_metadata_t meta;metadata_read(path,&meta);
     const char *base=strrchr(path,'/');
     snprintf(name,sizeof(name),"%s",meta.title[0]?meta.title:base?base+1:path);
     snprintf(performer,sizeof(performer),"%s",metadata_shown_artist(&meta));
    }
   }
   if(!name[0])snprintf(name,sizeof(name),"%s",tr("player_no_track_loaded"));
   lv_label_set_text(r->label,name);
   lv_label_set_text(r->artist,performer[0]?performer:tr("zero_artist_unknown"));
   lv_label_set_text_fmt(r->number,"%d",index+1);
   lv_obj_set_y(r->button,index*FLOW_PITCH);
  }
  lv_obj_set_hidden(r->button,false);row_mark(r);
 }
}
static void scroll_cb(lv_event_t *e) {
 if(lv_event_get_code(e)==LV_EVENT_SCROLL_BEGIN)scroll_guard=true;
 bind_rows();
}
static void row_cb(lv_event_t *e) {
 flow_row_t *r=lv_event_get_user_data(e);
 if(lv_event_get_code(e)==LV_EVENT_PRESSED) {
  pressed_index=r->index;pressed_revision=playlist_revision();scroll_guard=false;return;
 }
 if(scroll_guard || scrubbing || switcher_back_drag_active() || player_sheet_drag_active())return;
 if(r->index<0 || r->index!=pressed_index || pressed_revision!=playlist_revision() || r->revision!=pressed_revision)return;
 if(device_state_play_queue_index(r->index)){player_refresh_now_playing();refresh();}
}
static void seek_cb(lv_event_t *e) {
 lv_event_code_t code=lv_event_get_code(e);
 if(code==LV_EVENT_PRESSED)scrubbing=true;
 if(code==LV_EVENT_PRESS_LOST){scrubbing=false;refresh();return;}
 if(code==LV_EVENT_RELEASED) {
  device_state_t state;device_state_get(&state);
  if(scrubbing && !state.live && isfinite(state.progress_total_secs) && state.progress_total_secs>0)
   device_state_seek(state.progress_total_secs*lv_slider_get_value(seek)/1000.0);
  scrubbing=false;refresh();
 }
}
static void transport(lv_event_t *e) {
 if(switcher_back_drag_active())return;
 intptr_t action=(intptr_t)lv_event_get_user_data(e);
 if(action<0)player_screen_prev();else if(action>0)player_screen_next();else player_key_play_pause();
 refresh();
}
static void mode_cb(lv_event_t *e){player_aux_mode_event(e);refresh();}
static void more_cb(lv_event_t *e){player_aux_more_event(e);}
static void refresh(void) {
 if(!screen || lv_screen_active()!=screen || !power_screen_is_on())return;
 device_state_t state;device_state_get(&state);
 flow_cover_update(player_cover_image());
 const char *name=state.metadata.title;
 if(!name[0]){const char *base=strrchr(state.current_file,'/');name=base?base+1:state.current_file;}
 lv_obj_set_style_text_font(elapsed,state.live?&font_ui_36_bold:&font_ui_64_bold,0);
 caption(title,name[0]?name:tr("player_no_track_loaded"));caption(artist,metadata_shown_artist(&state.metadata));
 const lv_image_dsc_t *mark=state.live && state.status==AUDIO_STATUS_PLAYING?&icon_stop:state.status==AUDIO_STATUS_PLAYING?&icon_pause:&icon_play;
 if(lv_image_get_src(play_icon)!=mark)lv_image_set_src(play_icon,mark);
 player_aux_refresh(mode,mode_icon,more,more_icon);
 bool loaded=state.current_file[0] || state.live;
 lv_obj_t *buttons[]={prev,next};
 for(size_t i=0;i<2;i++){if(loaded && !state.live)lv_obj_remove_state(buttons[i],LV_STATE_DISABLED);else lv_obj_add_state(buttons[i],LV_STATE_DISABLED);}
 bool timed=!state.live && isfinite(state.progress_total_secs) && state.progress_total_secs>0;
 lv_obj_set_hidden(seek,!timed);
 if(!scrubbing) {
  char text[32];clock_text(text,sizeof(text),state.progress_current_secs);caption(elapsed,state.live?tr("zero_live_badge"):text);
  clock_text(text,sizeof(text),state.progress_total_secs);caption(total,state.live?tr("zero_on_air"):text);
  if(timed) {
   double ratio=state.progress_current_secs/state.progress_total_secs;
   int v=isfinite(ratio)?(int)(fmax(0,fmin(1,ratio))*1000):0;
   if(lv_slider_get_value(seek)!=v)lv_slider_set_value(seek,v,LV_ANIM_OFF);
  }
 }
 int n=state.live?0:playlist_count();unsigned rev=playlist_revision();int playing=state.live?-1:playlist_current_index();
 if(n!=count || rev!=revision) {
  scroll_guard=true;pressed_index=-1;count=n;revision=rev;
  int max_rows=(INT_MAX/4)/FLOW_PITCH;
  lv_obj_set_height(body,count>0?(count<max_rows?count:max_rows)*FLOW_PITCH:1);
  for(int i=0;i<FLOW_POOL;i++)rows[i].index=-1;
  lv_obj_update_layout(viewport);
 }
 current=playing;
 char heading[64];snprintf(heading,sizeof(heading),"%s / %d",tr("trackmenu_queue"),count);caption(queue_caption,heading);
 caption(lyrics_tab,tr("trackmenu_lyrics"));
 caption(empty,state.live?tr("zero_queue_live"):tr("zero_queue_empty"));
 lv_obj_set_hidden(empty,lyrics_mode || count>0);
 lv_obj_set_hidden(viewport,lyrics_mode);lv_obj_set_hidden(lyrics_view,!lyrics_mode);
 theme_zero_style(queue_caption,LV_STYLE_TEXT_COLOR,lyrics_mode?ZERO_GREY:ZERO_RED,0);
 theme_zero_style(lyrics_tab,LV_STYLE_TEXT_COLOR,lyrics_mode?ZERO_RED:ZERO_GREY,0);
 if(lyrics_mode)lyrics_refresh(&state);else bind_rows();
}
void flow_cover_update(const lv_image_dsc_t *cover) {
 if(!cover_image)return;
 bool valid=cover && cover->header.w && cover->header.h;
 if(!valid) {
  lv_image_set_src(cover_image,NULL);
  lv_obj_set_hidden(cover_image,true);lv_obj_set_hidden(cover_placeholder,false);return;
 }
 if(lv_image_get_src(cover_image)!=cover) {
  lv_image_set_src(cover_image,cover);
  int side=cover->header.w>cover->header.h?cover->header.w:cover->header.h;
  int scale=96*256/side;if(scale<1)scale=1;
  lv_image_set_scale(cover_image,scale);
  lv_obj_center(cover_image);
 }
 lv_obj_set_hidden(cover_placeholder,true);lv_obj_set_hidden(cover_image,false);
}
static void tick(lv_timer_t *t){(void)t;refresh();}
static void shown(lv_event_t *e) {
 (void)e;back_btn_hide_on_screen(screen,true);refresh();
 if(!lyrics_mode && current>=0){lv_obj_scroll_to_y(viewport,current*FLOW_PITCH,LV_ANIM_OFF);bind_rows();}
 lv_timer_resume(timer);
}
static void hidden(lv_event_t *e){(void)e;back_btn_hide_on_screen(screen,false);scrubbing=false;pressed_index=-1;lv_timer_pause(timer);}
static lv_obj_t *text(lv_obj_t *p,const char *s,int x,int y,int w,const lv_font_t *font,uint32_t color) {
 lv_obj_t *l=lv_label_create(p);lv_obj_set_pos(l,x,y);lv_obj_set_width(l,w);lv_label_set_text(l,s);
 lv_obj_set_style_text_font(l,font,0);theme_zero_style(l,LV_STYLE_TEXT_COLOR,color,0);return l;
}
static lv_obj_t *button(lv_obj_t *parent,int x,int y,int w,int h,uint32_t bg) {
 lv_obj_t *b=lv_button_create(parent);lv_obj_remove_style_all(b);lv_obj_set_style_bg_opa(b,LV_OPA_COVER,0);lv_obj_set_pos(b,x,y);lv_obj_set_size(b,w,h);
 theme_zero_style(b,LV_STYLE_BG_COLOR,bg,0);theme_zero_style(b,LV_STYLE_BG_COLOR,ZERO_PRESSED,LV_STATE_PRESSED);
 lv_obj_set_style_radius(b,h/2,0);lv_obj_set_style_shadow_width(b,0,0);lv_obj_set_style_border_width(b,0,0);
 lv_obj_set_style_pad_all(b,0,0);lv_obj_set_scrollable(b,false);lv_obj_set_style_opa(b,LV_OPA_40,LV_STATE_DISABLED);return b;
}
static lv_obj_t *glyph(lv_obj_t *b,const lv_image_dsc_t *src,int scale) {
 lv_obj_t *i=lv_image_create(b);lv_image_set_src(i,src);lv_image_set_scale(i,scale);lv_obj_center(i);
 theme_zero_style(i,LV_STYLE_IMAGE_RECOLOR,ZERO_WHITE,0);lv_obj_set_style_image_recolor_opa(i,LV_OPA_COVER,0);return i;
}
void flow_init(gui_config_t *cfg) {
 if(screen)return;
 screen=lv_obj_create(NULL);theme_zero_style(screen,LV_STYLE_BG_COLOR,ZERO_BLACK,0);lv_obj_set_style_pad_all(screen,0,0);
 lv_obj_set_style_border_width(screen,0,0);lv_obj_set_scrollable(screen,false);
 int top=cfg->top_bar_height+cfg->padding,w=cfg->screen_width-48;
 lv_obj_t *back=button(screen,cfg->screen_width-cfg->padding-56,cfg->top_bar_height+cfg->padding,56,56,ZERO_BLACK);
 glyph(back,&icon_chevron_left,256);lv_obj_add_event_cb(back,back_btn_cb,LV_EVENT_CLICKED,NULL);
 cover_frame=lv_obj_create(screen);lv_obj_remove_style_all(cover_frame);
 lv_obj_set_pos(cover_frame,24,top+8);lv_obj_set_size(cover_frame,96,96);
 theme_zero_style(cover_frame,LV_STYLE_BG_COLOR,ZERO_SURFACE,0);
 lv_obj_set_style_bg_opa(cover_frame,LV_OPA_COVER,0);lv_obj_set_style_radius(cover_frame,12,0);
 lv_obj_set_style_clip_corner(cover_frame,true,0);lv_obj_set_scrollable(cover_frame,false);
 cover_placeholder=zero_art(cover_frame,ZERO_ICON_MUSIC_BASE+1,48,48);lv_obj_center(cover_placeholder);
 cover_image=lv_image_create(cover_frame);lv_obj_set_hidden(cover_image,true);
 title=text(screen,tr("player_no_track_loaded"),136,top+4,w-184,&font_ui_36_bold,ZERO_WHITE);lv_obj_set_height(title,76);lv_label_set_long_mode(title,LV_LABEL_LONG_DOT);
 artist=text(screen,"",136,top+82,w-112,&font_ui_22,ZERO_GREY);lv_obj_set_height(artist,32);lv_label_set_long_mode(artist,LV_LABEL_LONG_DOT);
 elapsed=text(screen,"0:00",24,top+112,288,&font_ui_64_bold,ZERO_WHITE);
 total=text(screen,"0:00",cfg->screen_width-170,top+144,146,&font_ui_24,ZERO_GREY);lv_obj_set_style_text_align(total,LV_TEXT_ALIGN_RIGHT,0);
 seek=lv_slider_create(screen);lv_obj_set_pos(seek,24,top+196);lv_obj_set_size(seek,w,4);lv_slider_set_range(seek,0,1000);
 theme_zero_style(seek,LV_STYLE_BG_COLOR,ZERO_PRESSED,LV_PART_MAIN);theme_zero_style(seek,LV_STYLE_BG_COLOR,ZERO_RED,LV_PART_INDICATOR);
 theme_zero_style(seek,LV_STYLE_BG_COLOR,ZERO_RED,LV_PART_KNOB);lv_obj_set_style_pad_all(seek,5,LV_PART_KNOB);lv_obj_set_ext_click_area(seek,12);
 lv_obj_add_event_cb(seek,seek_cb,LV_EVENT_ALL,NULL);
 int cy=top+258;
 lv_obj_t *play=button(screen,(cfg->screen_width-80)/2,cy-40,80,80,ZERO_RED);play_icon=glyph(play,&icon_play,219);lv_obj_set_style_image_recolor(play_icon,lv_color_white(),0);lv_obj_add_event_cb(play,transport,LV_EVENT_CLICKED,NULL);
 prev=button(screen,104,cy-28,56,56,ZERO_SURFACE);glyph(prev,&icon_skip_back,201);lv_obj_add_event_cb(prev,transport,LV_EVENT_CLICKED,(void *)(intptr_t)-1);
 next=button(screen,cfg->screen_width-160,cy-28,56,56,ZERO_SURFACE);glyph(next,&icon_skip_forward,201);lv_obj_add_event_cb(next,transport,LV_EVENT_CLICKED,(void *)(intptr_t)1);
 mode=button(screen,24,cy-24,48,48,ZERO_BLACK);mode_icon=glyph(mode,&icon_repeat_off,183);lv_obj_add_event_cb(mode,mode_cb,LV_EVENT_CLICKED,NULL);
 more=button(screen,cfg->screen_width-72,cy-24,48,48,ZERO_BLACK);more_icon=glyph(more,&icon_ellipsis_vertical,183);lv_obj_add_event_cb(more,more_cb,LV_EVENT_CLICKED,NULL);
 queue_caption=text(screen,"",24,top+312,w-148,&font_ui_18,ZERO_GREY);
 lv_obj_set_ext_click_area(queue_caption,12);lv_obj_set_clickable(queue_caption,true);
 lv_obj_add_event_cb(queue_caption,content_pick,LV_EVENT_CLICKED,(void *)(intptr_t)0);
 lyrics_tab=text(screen,tr("trackmenu_lyrics"),cfg->screen_width-152,top+312,128,&font_ui_18,ZERO_GREY);
 lv_label_set_long_mode(lyrics_tab,LV_LABEL_LONG_DOT);lv_obj_set_height(lyrics_tab,32);
 lv_obj_set_style_text_align(lyrics_tab,LV_TEXT_ALIGN_RIGHT,0);lv_obj_set_ext_click_area(lyrics_tab,12);
 lv_obj_set_clickable(lyrics_tab,true);lv_obj_add_event_cb(lyrics_tab,content_pick,LV_EVENT_CLICKED,(void *)(intptr_t)1);
 int list_top=top+348;
 viewport=lv_obj_create(screen);lv_obj_remove_style_all(viewport);lv_obj_set_pos(viewport,24,list_top);lv_obj_set_size(viewport,w,cfg->screen_height-list_top-24);
 lv_obj_set_scroll_dir(viewport,LV_DIR_VER);lv_obj_add_style(viewport,&theme_style_scrollbar,LV_PART_SCROLLBAR);lv_obj_set_scrollbar_mode(viewport,LV_SCROLLBAR_MODE_AUTO);
 body=lv_obj_create(viewport);lv_obj_remove_style_all(body);lv_obj_set_size(body,w,1);lv_obj_set_scrollable(body,false);
 for(int i=0;i<FLOW_POOL;i++) {
  flow_row_t *r=&rows[i];r->index=-1;r->button=button(body,0,0,w,FLOW_PITCH-8,ZERO_SURFACE);
  lv_obj_set_style_radius(r->button,16,0);lv_obj_set_style_border_width(r->button,1,0);theme_zero_style(r->button,LV_STYLE_BORDER_COLOR,ZERO_BORDER,0);
  r->number=text(r->button,"",14,24,44,&font_ui_18,ZERO_GREY);
  r->label=text(r->button,"",62,7,w-88,&font_ui_24,ZERO_WHITE);lv_obj_set_height(r->label,30);lv_label_set_long_mode(r->label,LV_LABEL_LONG_DOT);
  r->artist=text(r->button,"",62,40,w-88,&font_ui_18,ZERO_GREY);lv_obj_set_height(r->artist,24);lv_label_set_long_mode(r->artist,LV_LABEL_LONG_DOT);
  r->mark=lv_obj_create(r->button);lv_obj_remove_style_all(r->mark);lv_obj_set_pos(r->mark,0,18);lv_obj_set_size(r->mark,3,36);theme_zero_style(r->mark,LV_STYLE_BG_COLOR,ZERO_RED,0);lv_obj_set_style_bg_opa(r->mark,LV_OPA_COVER,0);lv_obj_set_clickable(r->mark,false);
  lv_obj_add_event_cb(r->button,row_cb,LV_EVENT_PRESSED,r);lv_obj_add_event_cb(r->button,row_cb,LV_EVENT_CLICKED,r);lv_obj_set_hidden(r->button,true);
 }
 lv_obj_add_event_cb(viewport,scroll_cb,LV_EVENT_SCROLL,NULL);lv_obj_add_event_cb(viewport,scroll_cb,LV_EVENT_SCROLL_BEGIN,NULL);
 empty=text(screen,"",24,list_top+20,w,&font_ui_22,ZERO_GREY);lv_label_set_long_mode(empty,LV_LABEL_LONG_WRAP);
 lyrics_view=lv_obj_create(screen);lv_obj_remove_style_all(lyrics_view);
 lv_obj_set_pos(lyrics_view,24,list_top);lv_obj_set_size(lyrics_view,w,cfg->screen_height-list_top-24);
 lv_obj_set_scroll_dir(lyrics_view,LV_DIR_VER);lv_obj_add_style(lyrics_view,&theme_style_scrollbar,LV_PART_SCROLLBAR);
 lv_obj_set_hidden(lyrics_view,true);lv_obj_set_scrollbar_mode(lyrics_view,LV_SCROLLBAR_MODE_AUTO);
 lyrics_body=lv_obj_create(lyrics_view);lv_obj_remove_style_all(lyrics_body);lv_obj_set_size(lyrics_body,w,1);lv_obj_set_scrollable(lyrics_body,false);
 for(int i=0;i<FLOW_LYRIC_POOL;i++) {
  lyric_indices[i]=-1;lyric_rows[i]=text(lyrics_body,"",0,0,w,&font_ui_24,ZERO_WHITE);
  lv_label_set_long_mode(lyric_rows[i],LV_LABEL_LONG_WRAP);lv_obj_set_style_text_line_space(lyric_rows[i],6,0);
  lv_obj_set_clickable(lyric_rows[i],false);lv_obj_set_hidden(lyric_rows[i],true);
 }
 lyrics_note=text(lyrics_view,"",0,12,w,&font_ui_22,ZERO_GREY);lv_label_set_long_mode(lyrics_note,LV_LABEL_LONG_WRAP);
 lv_obj_add_event_cb(lyrics_view,lyrics_scroll,LV_EVENT_SCROLL,NULL);
 lv_obj_add_event_cb(lyrics_view,lyrics_scroll,LV_EVENT_SCROLL_BEGIN,NULL);
 switcher_attach_back_gesture(lyrics_view);
 switcher_attach_back_gesture(screen);switcher_attach_back_gesture(viewport);
 timer=lv_timer_create(tick,1000,NULL);lv_timer_pause(timer);
 lv_obj_add_event_cb(screen,shown,LV_EVENT_SCREEN_LOADED,NULL);lv_obj_add_event_cb(screen,hidden,LV_EVENT_SCREEN_UNLOADED,NULL);
}
bool flow_is_visible(void){return screen && lv_screen_active()==screen;}
// The words tab, for the menu's online search: the results page comes back
// here and the saved lyrics show in its place, the queue tab left as it was.
void flow_lyrics_show(void) {
	if(!screen)return;
	lyrics_mode=true;
	refresh();
}
void flow_close(void) {
	if (screen && lv_screen_active() == screen) {
		back_btn_cb(NULL);
	}
}

void flow_open(void){if(!screen || lv_screen_active()==screen)return;if(player_sheet_is_open())player_sheet_close(false);switch_screen(screen);}
