/* Headless LVGL smoke test. All playback/library stubs below are test-only. */
#include "lvgl/lvgl.h"
#include "src/gui/zero/sport.h"
#include "src/gui/zero/flow.h"
#include "src/gui/zero/tape.h"
#include "src/gui/zero/weather.h"
#include "src/gui/zero/weather_data.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/icons.h"
#include "src/system/net/wifi.h"
#include "src/gui/zero/widgets.h"
#include "src/gui/zero/home_menu.h"
#include "src/gui/zero/home_settings.h"
#include "src/gui/zero/design.h"
#include "src/gui/zero/splash.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/tabbar.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/popover.h"
#include "src/gui/wireless/wireless.h"
#include "src/gui/streaming/streaming.h"
#include "src/gui/shell/morepage.h"
#include "src/gui/library/music.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/theme.h"
#include "src/gui/settings/appearance.h"
#include "src/gui/fonts/fonts.h"
#include "src/system/playback/device_state.h"
#include "src/system/core/config.h"
#include "src/gui/library/medialist.h"
#include <assert.h>
#include <stdatomic.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FONT(N) lv_font_t font_ui_##N;
FONT(14) FONT(16) FONT(18) FONT(20) FONT(22) FONT(24) FONT(26) FONT(28) FONT(32) FONT(72)
FONT(20_bold) FONT(22_bold) FONT(24_bold) FONT(36_bold) FONT(64_bold)
static void (*font_cb)(void);
static bool large,card=true;
static int tracks=20;
static device_state_t state;
static int plays,nexts,prevs,player_opens,playlist_opens;
static lv_obj_t *harness_veil;
static bool test_drag;
static int mode_actions,more_actions;static lv_obj_t *more_anchor;
static lv_obj_t *sports;
lv_obj_t *browser_screen,*musicsettings_screen,*player_screen;
lv_obj_t *wifisettings_screen,*btsettings_screen,*airplay_screen,*wifitransfer_screen,*sonixlink_screen,*dlna_screen;
lv_obj_t *metronomepage_screen,*dacpage_screen,*gearboypage_screen,*qobuz_screen,*tidal_screen,*podcast_screen,*radiopage_screen;
void qobuzpage_init(gui_config_t *c){(void)c;qobuz_screen=lv_obj_create(NULL);}
void tidalpage_init(gui_config_t *c){(void)c;tidal_screen=lv_obj_create(NULL);}
void podcastpage_init(gui_config_t *c){(void)c;podcast_screen=lv_obj_create(NULL);}
void ebookpage_open(void){}
void filespage_open(void){}
void flappybird_open(void){}
bool fonts_large_text(void){return large;}
bool fonts_set_large_text(bool enabled){large=enabled;return true;}
lv_obj_t *bootlogopage_screen;
void topbar_set_battery_percent(bool shown){(void)shown;}
void topbar_set_clock_position(int position){(void)position;}
void player_set_statusbar_always(bool enabled){(void)enabled;}
bool player_statusbar_always(void){return false;}
bool corners_enabled(void){return false;}
void corners_set_enabled(bool enabled){(void)enabled;}
void fonts_register_change(void (*cb)(void)){font_cb=cb;}
static const char *preview_language="Russian";
const char *lang_current(void){return preview_language;}
static const char *preview_translation(const char *key) {
 static struct {char *key,*value;} entries[14][4096];static size_t counts[14];static bool loaded[14];
 const char *languages[]={"Russian","English","Deutsch","Español","Français","Italiano","Nederlands","Norsk","Polski","Português BR","Ukrainian","Čeština","Chinese","Japanese"};
 int language=0;for(int i=0;i<14;i++)if(!strcmp(preview_language,languages[i]))language=i;
 if(!loaded[language]) {
  loaded[language]=true;char path[256];
  snprintf(path,sizeof(path),"../sonix-packer/assets/R1/usr/resource/sonix/language/%s.ini",languages[language]);
  FILE *f=fopen(path,"r");assert(f);char line[4096];
  while(fgets(line,sizeof(line),f) && counts[language]<4096) {
   char *eq=strchr(line,'=');if(!eq || line[0]=='#' || line[0]==';')continue;
   *eq='\0';char *end=eq-1;while(end>=line && (*end==' ' || *end=='\t'))*end--='\0';
   char *value=eq+1;while(*value==' ' || *value=='\t')value++;
   value[strcspn(value,"\r\n")]='\0';
   char *write=value;for(char *read=value;*read;read++) {
    if(*read=='\\' && read[1]){read++;*write++=*read=='n'?'\n':*read=='t'?'\t':*read;}else *write++=*read;
   }
   *write='\0';size_t i=counts[language]++;
   entries[language][i].key=strdup(line);entries[language][i].value=strdup(value);
  }
  fclose(f);
 }
 for(size_t i=0;i<counts[language];i++)if(!strcmp(key,entries[language][i].key))return entries[language][i].value;
 return key;
}
const char *tr(const char *s){return preview_translation(s);}
const char *config_get(const char*a,const char*b,const char*c){if(!strcmp(a,"zero_weather") && !strcmp(b,"temperature"))return "-3";return c;}
long config_get_int(const char*a,const char*b,long c){if(!strcmp(a,"zero_weather")){if(!strcmp(b,"updated"))return (long)time(NULL)-4000;if(!strcmp(b,"code"))return 71;}return c;}
bool config_get_bool(const char*a,const char*b,bool c){if(!strcmp(a,"ui") && !strcmp(b,"zero_design"))return false;(void)a;(void)b;return c;}
void config_set(const char*a,const char*b,const char*c){(void)a;(void)b;(void)c;}
void config_set_int(const char*a,const char*b,long c){(void)a;(void)b;(void)c;}
void config_set_bool(const char*a,const char*b,bool c){(void)a;(void)b;(void)c;}
bool config_save(void){return true;}
static bool weather_wifi;static atomic_int weather_requests;static atomic_bool weather_fail;
void wifi_get_status(wifi_status_t *s){memset(s,0,sizeof(*s));if(weather_wifi)s->state=WIFI_STATE_CONNECTED;}
void power_pause_in_standby(lv_timer_t *t){(void)t;}
void thread_be_background(const char *n){(void)n;}
bool http_get(const char *u,char **o,size_t *l,size_t c,int t){
 (void)l;assert(t==8 && c<=32768);atomic_fetch_add(&weather_requests,1);if(atomic_load(&weather_fail))return false;
 if(strstr(u,"geocoding-api")) {
  if(!strcmp(preview_language,"English"))*o=strdup("{\"results\":[{\"name\":\"Lunara\",\"latitude\":55.79,\"longitude\":49.12,\"admin1\":\"Demo region\",\"country\":\"Demo world\"}]}");
  else *o=strdup("{\"results\":[{\"name\":\"Казань\",\"latitude\":55.79,\"longitude\":49.12,\"admin1\":\"Татарстан\",\"country\":\"Россия\"}]}");
 }
 else {assert(strstr(u,"latitude=55.79000"));char body[256];snprintf(body,sizeof(body),"{\"current\":{\"temperature_2m\":2,\"weather_code\":3,\"is_day\":1,\"time\":%lld}}",(long long)time(NULL));*o=strdup(body);}
 return true;
}
char *http_url_encode(const char *in,char *out,size_t cap){snprintf(out,cap,"%s",in);return out;}
/* Keyboard is a separate, unchanged component; the settings page uses its public API. */
static lv_obj_t *test_keyboard;
keyboard_t *keyboard_create(lv_obj_t *p,int w,int h,lv_obj_t *f,const lv_image_dsc_t *i,const char *s,lv_event_cb_t cb,void *u){(void)f;(void)i;(void)s;(void)cb;(void)u;test_keyboard=lv_obj_create(p);lv_obj_set_size(test_keyboard,w,h);lv_obj_align(test_keyboard,LV_ALIGN_BOTTOM_MID,0,0);return (keyboard_t*)test_keyboard;}
void keyboard_set_visible(keyboard_t*k,bool v){lv_obj_set_hidden((lv_obj_t*)k,!v);}
void keyboard_style_caret(lv_obj_t*f){(void)f;}
void keyboard_show_caret(lv_obj_t*f,bool b){(void)f;(void)b;}
void bootlogo_follow(bool dark,int accent){(void)dark;(void)accent;}
bool gui_card_available(void){return card;}
void gui_notify_popup(const char*s){(void)s;}
bool usb_storage_active(void){return false;}
bool library_scan_running(void){return false;}
int library_track_count(void){return tracks;}
void libraryscan_choose_folders(void){}
void search_open(void){}
void playlistpage_open(void){playlist_opens++;}
static int last_medialist=-1;
void medialist_open(const char*t,library_list_t a,library_filter_t b,const char*c){(void)t;last_medialist=(int)a;(void)b;(void)c;}
void coverflow_attach_edge(lv_obj_t*o,gui_config_t*c){(void)o;(void)c;}
bool coverflow_drag_active(void){return false;}
bool switcher_back_drag_active(void){return false;}
void switcher_attach_back_gesture(lv_obj_t*o){(void)o;}
void back_btn_hide_on_screen(lv_obj_t *s,bool h){(void)s;(void)h;}
void back_btn_cb(lv_event_t *e){(void)e;}
void switch_screen(lv_obj_t*o){lv_screen_load(o);}
void switch_screen_return_to(lv_obj_t*o){lv_screen_load(o);}
void switch_screen_cb(lv_event_t*e){switch_screen(lv_event_get_user_data(e));}
bool player_sheet_drag_active(void){return test_drag;}
bool player_sheet_is_open(void){return false;}
void player_sheet_attach_drag(lv_obj_t*o,bool b){(void)o;(void)b;}
void player_sheet_open(bool b){(void)b;player_opens++;}
void player_aux_mode_event(lv_event_t *e){(void)e;mode_actions++;}
void player_aux_more_event(lv_event_t *e){more_actions++;more_anchor=lv_event_get_current_target(e);}
void player_aux_refresh(lv_obj_t *b,lv_obj_t *i,lv_obj_t *m,lv_obj_t *mi){
 lv_obj_set_hidden(b,state.live);lv_obj_set_hidden(m,state.live);
 lv_image_set_src(i,mode_actions?&icon_shuffle:&icon_repeat_off);
 lv_obj_set_style_image_recolor(i,mode_actions?theme()->accent:theme()->text_secondary,0);
 lv_image_set_src(mi,&icon_ellipsis_vertical);
}
void player_sheet_open_full(bool b){player_sheet_open(b);}
void player_lyrics_search_online(void){}
void player_lyrics_offer_download(void){}
static player_layout_t harness_layout=PLAYER_LAYOUT_STANDARD;
player_layout_t player_layout_get(void){return harness_layout;}
void player_layout_set(player_layout_t layout){harness_layout=layout;}
void switcher_set_player_return(lv_obj_t*o){(void)o;}
void switcher_set_back_guard(lv_obj_t*o,bool(*h)(void)){(void)o;(void)h;}
void switcher_set_back_guard_peek(lv_obj_t*o,bool(*p)(void)){(void)o;(void)p;}
void trackmenu_open_queue(void){}
void trackmenu_playback_mode(lv_obj_t*o){(void)o;}
void playlistpage_add_track(const char*p){(void)p;}
lv_obj_t *details_screen;lv_obj_t *playlistpage_screen;
void player_sheet_close(bool b){(void)b;}
bool power_screen_is_on(void){return true;}
void player_screen_prev(void){prevs++;}
void player_screen_next(void){nexts++;}
void player_key_play_pause(void){plays++;state.status=state.status==AUDIO_STATUS_PLAYING?AUDIO_STATUS_PAUSED:AUDIO_STATUS_PLAYING;}
static int flow_count=10000,flow_current=0,flow_jumps;static unsigned flow_revision=1;
int playlist_count(void){return flow_count;}
int playlist_current_index(void){return flow_current;}
unsigned playlist_revision(void){return flow_revision;}
bool playlist_path_at(int index,char *path,size_t cap){if(index<0 || index>=flow_count)return false;snprintf(path,cap,"/music/Track-%05d.flac",index+1);return true;}
bool library_track_title(const char *path,char *out,size_t cap){
 int number=0;sscanf(path,"/music/Track-%d.flac",&number);
 const char *names[]={"Nightcall","After Hours","Night Drive","Into the Night"};
 if(number>=1 && number<=4)snprintf(out,cap,"%s",names[number-1]);
 else snprintf(out,cap,"Track %d",number);
 return true;
}
bool library_track_names(const char *path,char *name,size_t name_cap,char *artist,size_t artist_cap){
 library_track_title(path,name,name_cap);
 int number=0;sscanf(path,"/music/Track-%d.flac",&number);
 const char *artists[]={"Kavinsky","The Weeknd","Chromatics","Julee Cruise"};
 snprintf(artist,artist_cap,"%s",number>=1 && number<=4?artists[number-1]:"Test artist");
 return true;
}
void metadata_read(const char *p,song_metadata_t *m){(void)p;memset(m,0,sizeof(*m));}
bool device_state_play_queue_index(int index){flow_current=index;flow_jumps++;return true;}
static const lv_image_dsc_t *flow_test_cover;
const lv_image_dsc_t *player_cover_image(void){return flow_test_cover;}
static unsigned test_lyric_revision=1;static bool test_lyrics_loaded=true;
static lyrics_line_t test_lyric_lines[]={{0,"First line of the song"},{30000,"The next verse begins here"},{70000,"Another line to follow"},{100000,"This is the current line"},{130000,"A quiet pause before the chorus"},{160000,"The final words"}};
static lyrics_t test_lyrics={.lines=test_lyric_lines,.count=6,.synced=true};
const lyrics_t *player_lyrics_snapshot(bool *loaded,unsigned *rev){*loaded=test_lyrics_loaded;*rev=test_lyric_revision;return test_lyrics_loaded?&test_lyrics:NULL;}
char *metadata_read_lyrics(const char *path){(void)path;return NULL;}
void player_refresh_now_playing(void){}
void device_state_seek(double seconds){state.progress_current_secs=seconds;}
void device_state_get(device_state_t*out){*out=state;}
const char *metadata_shown_artist(const song_metadata_t*m){return m->artist;}
static void flush(lv_display_t*d,const lv_area_t*a,uint8_t*p){(void)a;(void)p;lv_display_flush_ready(d);}
static lv_point_t touch_point;
static lv_indev_state_t touch_state;
static void read_touch(lv_indev_t *indev, lv_indev_data_t *data) {
 (void)indev;
 data->point=touch_point;
 data->state=touch_state;
}
static void touch(lv_indev_t *indev,int x,int y,lv_indev_state_t status) {
 touch_point=(lv_point_t){x,y};
 touch_state=status;
 lv_tick_inc(20);
 lv_indev_read(indev);
 lv_obj_update_layout(lv_screen_active());
}
static void advance_ui(int ms) {
 for(int t=0;t<ms;t+=20){lv_tick_inc(20);lv_timer_handler();}
}
static void screenshot(lv_obj_t *screen,const char*name){
 lv_obj_update_layout(screen);
 lv_draw_buf_t*b=lv_snapshot_take(screen,LV_COLOR_FORMAT_XRGB8888);assert(b);
 char path[2048];snprintf(path,sizeof(path),"%s/%s.ppm",getenv("SONIX_ZERO_SCREENSHOT_DIR"),name);
 FILE*f=fopen(path,"wb");assert(f);fprintf(f,"P6\n%d %d\n255\n",(int)b->header.w,(int)b->header.h);
 for(unsigned y=0;y<b->header.h;y++)for(unsigned x=0;x<b->header.w;x++){
  const uint8_t*p=b->data+y*b->header.stride+x*4;uint8_t rgb[]={p[2],p[1],p[0]};fwrite(rgb,1,3,f);
 }
 fclose(f);lv_draw_buf_destroy(b);printf("Rendered %s\n",name);
}
static lv_obj_t *find_button(lv_obj_t *root,int y,int minwidth){
 for(uint32_t i=0;i<lv_obj_get_child_count(root);i++){lv_obj_t*c=lv_obj_get_child(root,i);if(lv_obj_has_class(c,&lv_button_class)&&lv_obj_get_y(c)==y&&lv_obj_get_width(c)>=minwidth)return c;}return NULL;
}
static lv_font_t font(int size,bool bold){
 char path[2048];snprintf(path,sizeof(path),"A:assets/fonts/%s.otf",bold?"bold":"default");
 lv_font_t*f=lv_tiny_ttf_create_file(path,size);assert(f);return *f;
}
int main(int argc,char **argv){
 setbuf(stdout,NULL);
 zero_weather_value_t weather;
 assert(zero_weather_parse("{\"current\":{\"temperature_2m\":-3.5,\"weather_code\":71,\"is_day\":0,\"time\":1796101200}}",&weather));
 assert(weather.temperature==-3.5 && weather.code==71 && !weather.day);
 assert(!zero_weather_parse("{\"current\":{\"temperature_2m\":null}}",&weather));
 assert(!zero_weather_parse("{}",&weather));
 assert(!zero_weather_parse("{broken",&weather));
 zero_weather_city_t cities[5];
 assert(zero_weather_parse_cities("{\"results\":[{\"name\":\"Люберцы\",\"latitude\":55.67,\"longitude\":37.89},{\"name\":\"bad\",\"latitude\":200}]}",cities,5)==1);
 assert(!strcmp(cities[0].name,"Люберцы"));
 int height=argc>1?atoi(argv[1]):800;
 lv_init();
#define SET(N,S,B) font_ui_##N=font(S,B)
 SET(14,14,0);SET(16,16,0);SET(18,18,0);SET(20,20,0);SET(22,22,0);SET(24,24,0);SET(26,26,0);SET(28,28,0);SET(32,32,0);SET(72,72,0);
 SET(20_bold,20,1);SET(22_bold,22,1);SET(24_bold,24,1);SET(36_bold,36,1);SET(64_bold,64,1);
 lv_display_t*d=lv_display_create(480,height);static uint32_t pixels[480*800];lv_display_set_color_format(d,LV_COLOR_FORMAT_XRGB8888);lv_display_set_buffers(d,pixels,NULL,sizeof(pixels),LV_DISPLAY_RENDER_MODE_FULL);lv_display_set_flush_cb(d,flush);
 theme_init();assert(theme_is_zero());gui_config_t cfg={480,(uint32_t)height,15,44,"/tmp"};
 music_screen=lv_obj_create(NULL);browser_screen=lv_obj_create(NULL);musicsettings_screen=lv_obj_create(NULL);
 music_init(&cfg);lv_screen_load(music_screen);lv_timer_handler();screenshot(music_screen,height==800?"music-lvgl":"music-720-lvgl");
 lv_obj_t *grid=lv_obj_get_child(music_screen,0);
 lv_obj_scroll_to_y(grid,10000,LV_ANIM_OFF);
 screenshot(music_screen,height==800?"music-more-lvgl":"music-more-720-lvgl");
 lv_obj_scroll_to_y(grid,0,LV_ANIM_OFF);
 // Verify real section factories and the shared geometry/Classic rollback.
 lv_obj_t *settings=lv_obj_create(NULL);
 lv_obj_t *body=settingsrow_page(settings,&cfg,"settings");
 lv_obj_t *row=settingsrow_add(body,"Оформление",NULL,NULL,NULL);
 settingsrow_add(body,"Музыка и звук",NULL,NULL,NULL);
 settingsrow_add(body,"Питание",NULL,NULL,NULL);
 lv_obj_t *toggle=NULL;
 settingsrow_toggle(body,"Bluetooth",&toggle,NULL);
 lv_obj_add_state(toggle,LV_STATE_CHECKED);
 lv_obj_update_layout(settings);assert(lv_obj_get_style_radius(row,0)==18);
 lv_screen_load(settings);screenshot(settings,height==800?"settings-lvgl":"settings-720-lvgl");
 theme_set_zero(false);theme_set_dark(false);lv_obj_update_layout(settings);assert(lv_obj_get_style_radius(row,0)==12);
 theme_set_dark(true);
 theme_set_zero(true);lv_obj_update_layout(settings);assert(lv_obj_get_style_radius(row,0)==18);
 lv_obj_t *tabscreen=lv_obj_create(NULL);tabbar_t tabs;
 lv_obj_t *tabbody=settingsrow_page(tabscreen,&cfg,"Настройки");tabbar_create(&tabs,tabbody);
 tabbar_add(&tabs,"Все",NULL,NULL);tabbar_add(&tabs,"Альбомы",NULL,NULL);tabbar_set_active(&tabs,1);
 theme_set_zero(false);theme_notify_screen_shown(tabscreen);theme_set_zero(true);theme_notify_screen_shown(tabscreen);
 assert(tabs.active==1);
 assert(lv_color_eq(lv_obj_get_style_bg_color(tabs.tabs[1],0),theme()->accent));
 wireless_screen=lv_obj_create(NULL);wifisettings_screen=lv_obj_create(NULL);btsettings_screen=lv_obj_create(NULL);
 airplay_screen=lv_obj_create(NULL);wifitransfer_screen=lv_obj_create(NULL);sonixlink_screen=lv_obj_create(NULL);dlna_screen=lv_obj_create(NULL);
 wireless_init(&cfg);lv_screen_load(wireless_screen);screenshot(wireless_screen,height==800?"wireless-lvgl":"wireless-720-lvgl");
 lv_obj_t *wiregrid=lv_obj_get_child(wireless_screen,0);
 assert(lv_obj_get_child_count(wiregrid)==6);
 theme_set_zero(false);assert(lv_obj_get_child_count(lv_obj_get_child(wiregrid,0))==2);
 theme_set_zero(true);assert(lv_obj_get_child_count(lv_obj_get_child(wiregrid,0))==4);
 streaming_screen=lv_obj_create(NULL);radiopage_screen=lv_obj_create(NULL);streaming_init(&cfg);
 lv_screen_load(streaming_screen);screenshot(streaming_screen,height==800?"streaming-lvgl":"streaming-720-lvgl");
 morepage_screen=lv_obj_create(NULL);metronomepage_screen=lv_obj_create(NULL);dacpage_screen=lv_obj_create(NULL);gearboypage_screen=lv_obj_create(NULL);morepage_init(&cfg);
 lv_screen_load(morepage_screen);screenshot(morepage_screen,height==800?"more-lvgl":"more-720-lvgl");
 lv_obj_t *moregrid=lv_obj_get_child(morepage_screen,0);
 assert(lv_obj_get_child_count(moregrid)==7 && lv_obj_is_scrollable(moregrid));
 lv_obj_update_layout(moregrid);assert(lv_obj_get_scroll_bottom(moregrid)>0);
 lv_obj_t *home=lv_obj_create(NULL),*books=lv_obj_create(NULL);
 lv_obj_add_style(home,&theme_style_screen,0);
 lv_obj_t **targets[]={&music_screen,&streaming_screen,&wireless_screen,&books,&morepage_screen,&settings};
 lv_obj_t *weather_settings=lv_obj_create(NULL);zero_weather_settings(weather_settings,&cfg);
 lv_obj_send_event(lv_obj_get_child(weather_settings,0),LV_EVENT_CLICKED,NULL);
 lv_obj_t *weather_page=lv_screen_active();
 screenshot(weather_page,height==800?"weather-settings-lvgl":"weather-settings-720-lvgl");
 lv_obj_t *home_body=zero_home_create(home,&cfg,targets);
 lv_screen_load(home);lv_obj_update_layout(home);
 int home_buttons=0;lv_obj_t *playlist_button=NULL;
 for(uint32_t i=0;i<lv_obj_get_child_count(home_body);i++) {
  lv_obj_t *b=lv_obj_get_child(home_body,i);
  if(!lv_obj_has_class(b,&lv_button_class) || lv_obj_is_hidden(b))continue;
  home_buttons++;
  if(lv_obj_get_y(b)==ZERO_HEADER && lv_obj_get_x(b)>200) playlist_button=b;
 }
 assert(home_buttons==7 && playlist_button); // six destinations and the existing player shortcut
 assert(!strcmp(lv_label_get_text(lv_obj_get_child(playlist_button,1)),"Плейлисты"));
 lv_obj_send_event(playlist_button,LV_EVENT_CLICKED,NULL);assert(playlist_opens==1);
 test_drag=true;lv_obj_send_event(playlist_button,LV_EVENT_CLICKED,NULL);assert(playlist_opens==1);test_drag=false;
 screenshot(home,height==800?"home-playlists-lvgl":"home-playlists-720-lvgl");
 // Main-menu editor: six-item limit, removal, add, swap, move and a settings escape.
 lv_obj_t *menu_link=lv_obj_create(NULL);zero_home_settings_add(menu_link,&cfg);
 lv_obj_send_event(lv_obj_get_child(menu_link,0),LV_EVENT_CLICKED,NULL);
 lv_obj_t *menu_page=lv_screen_active(),*menu_body=lv_obj_get_child(menu_page,1);
 assert(lv_obj_is_hidden(lv_obj_get_child(menu_body,8))); // no seventh-item action
 screenshot(menu_page,height==800?"home-menu-settings":"home-menu-settings-720");
 lv_obj_send_event(lv_obj_get_child(menu_body,7),LV_EVENT_CLICKED,NULL); // settings tile, slot six
 lv_obj_t *menu_picker=lv_screen_active(),*menu_options=lv_obj_get_child(menu_picker,1);
 lv_obj_send_event(lv_obj_get_child(menu_options,ZERO_HOME_OPTION_COUNT+3),LV_EVENT_CLICKED,NULL);
 assert(zero_home_menu_count()==5 && !lv_obj_is_hidden(lv_obj_get_child(menu_body,8)));
 lv_screen_load(home);lv_obj_t *settings_escape=find_button(home_body,78,40);assert(settings_escape && !lv_obj_is_hidden(settings_escape));
 lv_obj_send_event(settings_escape,LV_EVENT_CLICKED,NULL);assert(lv_screen_active()==settings);
 lv_screen_load(menu_page);lv_obj_send_event(lv_obj_get_child(menu_body,8),LV_EVENT_CLICKED,NULL);
 lv_obj_send_event(lv_obj_get_child(menu_options,1+ZERO_HOME_ALBUMS),LV_EVENT_CLICKED,NULL);
 assert(zero_home_menu_count()==6 && zero_home_menu_at(5)==ZERO_HOME_ALBUMS);
 assert(lv_obj_is_hidden(lv_obj_get_child(menu_body,8)) && !zero_home_menu_set(6,ZERO_HOME_ARTISTS));
 lv_obj_send_event(lv_obj_get_child(menu_body,3),LV_EVENT_CLICKED,NULL); // replace playlists with an existing album entry
 lv_obj_send_event(lv_obj_get_child(menu_options,1+ZERO_HOME_ALBUMS),LV_EVENT_CLICKED,NULL);
 assert(zero_home_menu_at(1)==ZERO_HOME_ALBUMS && zero_home_menu_at(5)==ZERO_HOME_PLAYLISTS);
 lv_screen_load(home);lv_obj_send_event(playlist_button,LV_EVENT_CLICKED,NULL);assert(last_medialist==LIBRARY_LIST_ALBUMS);
 lv_screen_load(menu_page);lv_obj_send_event(lv_obj_get_child(menu_body,3),LV_EVENT_CLICKED,NULL);
 lv_obj_send_event(lv_obj_get_child(menu_options,ZERO_HOME_OPTION_COUNT+1),LV_EVENT_CLICKED,NULL); // up
 assert(zero_home_menu_at(0)==ZERO_HOME_ALBUMS);
 // No scan/card: direct library shortcuts reuse the existing Music empty/error page.
 zero_home_menu_set(0,ZERO_HOME_ARTISTS);card=false;lv_screen_load(home);
 lv_obj_t *first_home_tile=find_button(home_body,ZERO_HEADER,100);assert(first_home_tile);
 lv_obj_send_event(first_home_tile,LV_EVENT_CLICKED,NULL);assert(lv_screen_active()==music_screen);card=true;
 zero_home_menu_set(0,ZERO_HOME_BLUETOOTH);lv_screen_load(home);
 lv_obj_send_event(first_home_tile,LV_EVENT_CLICKED,NULL);assert(lv_screen_active()==btsettings_screen);
 // Removing every tile still leaves Settings reachable, and reset restores all six.
 while(zero_home_menu_count())assert(zero_home_menu_remove(0));lv_screen_load(home);
 int visible_tiles=0;
 for(uint32_t i=0;i<lv_obj_get_child_count(home_body);i++) {
  lv_obj_t *o=lv_obj_get_child(home_body,i);
  if(lv_obj_has_class(o,&lv_button_class) && !lv_obj_is_hidden(o) && lv_obj_get_y(o)>=ZERO_HEADER && lv_obj_get_y(o)<(int)height-144)visible_tiles++;
 }
 assert(visible_tiles==0 && !lv_obj_is_hidden(settings_escape));
 lv_obj_send_event(settings_escape,LV_EVENT_CLICKED,NULL);assert(lv_screen_active()==settings);
 lv_screen_load(menu_page);lv_obj_send_event(lv_obj_get_child(menu_body,9),LV_EVENT_CLICKED,NULL);
 assert(zero_home_menu_count()==6 && zero_home_menu_at(1)==ZERO_HOME_PLAYLISTS && lv_obj_is_hidden(settings_escape));
 const zero_home_item_t demo_menu[]={ZERO_HOME_PLAYLISTS,ZERO_HOME_FAVOURITES,ZERO_HOME_FOLDERS,ZERO_HOME_ARTISTS,ZERO_HOME_ALL_TRACKS,ZERO_HOME_ALBUMS};
 for(int i=0;i<6;i++)assert(zero_home_menu_set(i,demo_menu[i]));
 lv_screen_load(home);screenshot(home,height==800?"home-custom-six":"home-custom-six-720");
 lv_screen_load(menu_page);screenshot(menu_page,height==800?"home-menu-settings-custom":"home-menu-settings-custom-720");
 zero_home_menu_reset();lv_screen_load(home);

 // Exercise the real asynchronous UI flow with an in-memory HTTP fixture.
 lv_screen_load(weather_page);lv_obj_t *wb=lv_obj_get_child(weather_page,1);
 lv_textarea_set_text(lv_obj_get_child(wb,1),"Казань");
 lv_obj_send_event(lv_obj_get_child(wb,2),LV_EVENT_CLICKED,NULL);
 lv_tick_inc(1001);lv_timer_handler();assert(atomic_load(&weather_requests)==0); // Wi-Fi off
 weather_wifi=true;
 for(int i=0;i<100 && lv_obj_is_hidden(lv_obj_get_child(wb,4));i++){lv_tick_inc(1001);lv_timer_handler();usleep(1000);}
 assert(!lv_obj_is_hidden(lv_obj_get_child(wb,4)) && atomic_load(&weather_requests)==1);
 assert(strstr(lv_label_get_text(lv_obj_get_child(lv_obj_get_child(wb,4),0)),"Казань"));
 lv_obj_send_event(lv_obj_get_child(wb,4),LV_EVENT_CLICKED,NULL);
 lv_screen_load(home);
 for(int i=0;i<100 && strcmp(lv_label_get_text(lv_obj_get_child(home_body,0)),"+2°");i++){lv_tick_inc(1001);lv_timer_handler();usleep(1000);}
 assert(!strcmp(lv_label_get_text(lv_obj_get_child(home_body,0)),"+2°"));
 assert(!strcmp(lv_label_get_text(lv_obj_get_child(home_body,1)),"Казань"));
 assert(atomic_load(&weather_requests)==2);
 // A new Wi-Fi connection retries immediately, including with a cached value.
 weather_wifi=false;lv_tick_inc(1001);lv_timer_handler();
 atomic_store(&weather_fail,true);weather_wifi=true;
 for(int i=0;i<150 && !strstr(lv_label_get_text(lv_obj_get_child(home_body,2)),"Не удалось");i++){lv_tick_inc(50);lv_timer_handler();usleep(1000);}
 assert(atomic_load(&weather_requests)==3);
 assert(strstr(lv_label_get_text(lv_obj_get_child(home_body,2)),"Не удалось"));
 // The failed request must not lock a cached weather value out for 30 minutes.
 atomic_store(&weather_fail,false);lv_tick_inc(61000);
 for(int i=0;i<150 && (atomic_load(&weather_requests)<4 || strstr(lv_label_get_text(lv_obj_get_child(home_body,2)),"Не удалось"));i++){lv_tick_inc(50);lv_timer_handler();usleep(1000);}
 assert(atomic_load(&weather_requests)==4);
 // Reconnect again bypasses the previous attempt delay.
 weather_wifi=false;lv_tick_inc(1001);lv_timer_handler();weather_wifi=true;
 for(int i=0;i<150 && atomic_load(&weather_requests)<5;i++){lv_tick_inc(50);lv_timer_handler();usleep(1000);}
 assert(atomic_load(&weather_requests)==5);
 // Manual update works on the settings page, without returning home.
 for(int i=0;i<50;i++){lv_tick_inc(50);lv_timer_handler();usleep(1000);}
 lv_screen_load(weather_page);lv_obj_t *update_now=lv_obj_get_child(wb,10);
 lv_obj_send_event(update_now,LV_EVENT_CLICKED,NULL);
 for(int i=0;i<150 && atomic_load(&weather_requests)<6;i++){lv_tick_inc(50);lv_timer_handler();usleep(1000);}
 assert(atomic_load(&weather_requests)==6);
 lv_screen_load(home);
 lv_obj_t *weather_toggle=lv_obj_get_child(lv_obj_get_child(wb,0),1);
 lv_obj_remove_state(weather_toggle,LV_STATE_CHECKED);lv_obj_send_event(weather_toggle,LV_EVENT_VALUE_CHANGED,NULL);
 assert(lv_obj_is_hidden(lv_obj_get_child(home_body,0)));
 lv_tick_inc(1001);lv_timer_handler();assert(atomic_load(&weather_requests)==6);
 weather_wifi=false;


 lv_obj_t *splash=zero_splash_create(lv_layer_sys(),&cfg);screenshot(splash,height==800?"splash-lvgl":"splash-720-lvgl");lv_obj_delete(splash);
 uint32_t sys_children=lv_obj_get_child_count(lv_layer_sys());zero_splash_begin(&cfg);zero_splash_end();assert(lv_obj_get_child_count(lv_layer_sys())==sys_children);
 confirm_init(&cfg);confirm_notice("SONIX ZERO","Настройки сохранены");
 screenshot(lv_layer_top(),height==800?"dialog-lvgl":"dialog-720-lvgl");confirm_close();
 lv_screen_load(music_screen);
 // Reorder/hidden-tile configuration survives skin changes and rebuilds.
 assert(music_tiles_in_use_count()==10);music_tiles_move_in_use(MUSIC_TILE_BROWSE,0);assert(music_tiles_in_use_at(0)==MUSIC_TILE_BROWSE);
 assert(music_tiles_move_hidden(MUSIC_TILE_YEARS,0));assert(music_tiles_in_use_count()==9);
 theme_set_zero(false);assert(music_tiles_in_use_at(0)==MUSIC_TILE_BROWSE);theme_set_zero(true);
 music_tiles_move_in_use(MUSIC_TILE_YEARS,5);music_tiles_move_in_use(MUSIC_TILE_BROWSE,9);assert(music_tiles_in_use_count()==10);
 // At large sizes, all tiles still retain visible captions and scroll access.
 large=true;font_ui_24=font(32,false);font_ui_24_bold=font(32,true);font_cb();lv_obj_update_layout(music_screen);
 screenshot(music_screen,height==800?"music-large-lvgl":"music-large-720-lvgl");
 large=false;font_ui_24=font(24,false);font_ui_24_bold=font(24,true);font_cb();
 snprintf(state.current_file,sizeof(state.current_file),"/music/Nightcall.flac");snprintf(state.metadata.title,sizeof(state.metadata.title),"Nightcall");snprintf(state.metadata.artist,sizeof(state.metadata.artist),"Kavinsky");state.status=AUDIO_STATUS_PLAYING;state.progress_current_secs=102;state.progress_total_secs=258;
 sport_init(&cfg);sport_open();sports=lv_screen_active();assert(sports!=music_screen);screenshot(sports,height==800?"sport-lvgl":"sport-720-lvgl");
 lv_obj_t*play=find_button(sports,height-276,110);assert(play);lv_obj_send_event(play,LV_EVENT_CLICKED,NULL);assert(plays==1&&state.status==AUDIO_STATUS_PAUSED);
 lv_obj_t*prev=find_button(sports,height-252,60);assert(prev);lv_obj_send_event(prev,LV_EVENT_CLICKED,NULL);assert(prevs==1);
 lv_obj_t*next=NULL;for(uint32_t i=0;i<lv_obj_get_child_count(sports);i++){lv_obj_t*c=lv_obj_get_child(sports,i);if(lv_obj_has_class(c,&lv_button_class)&&lv_obj_get_y(c)==height-252&&lv_obj_get_x(c)>200)next=c;}
 assert(next);lv_obj_send_event(next,LV_EVENT_CLICKED,NULL);assert(nexts==1);
 state.live=true;
 lv_obj_send_event(play,LV_EVENT_CLICKED,NULL);
 assert(lv_obj_has_state(next,LV_STATE_DISABLED));
 assert(lv_obj_has_state(prev,LV_STATE_DISABLED));
 state.live=false;
 assert(!find_button(sports,height-100,400));
 lv_obj_t *motto=NULL;
 for(uint32_t i=0;i<lv_obj_get_child_count(sports);i++) {
  lv_obj_t *o=lv_obj_get_child(sports,i);
  if(lv_obj_has_class(o,&lv_label_class) && !strcmp(lv_label_get_text(o),"KEEP MOVING"))motto=o;
 }
 assert(motto && !lv_obj_is_clickable(motto));
 lv_obj_t *home_footer=find_button(home_body,height-44-100,400);assert(home_footer);
 assert(!strcmp(lv_label_get_text(lv_obj_get_child(home_footer,0)),tr("queue_now_playing")));
 lv_obj_t *back=find_button(sports,cfg.top_bar_height+cfg.padding,56);assert(back);
 assert(lv_image_get_src(lv_obj_get_child(back,0))==&icon_chevron_left);
 for(uint32_t i=0;i<lv_obj_get_child_count(sports);i++) {
  lv_obj_t *o=lv_obj_get_child(sports,i);
  if(lv_obj_has_class(o,&lv_label_class))assert(strcmp(lv_label_get_text(o),"Спорт") && strcmp(lv_label_get_text(o),"SPORT"));
 }
 lv_obj_t *mode_button=find_button(sports,height-244,48);assert(mode_button);
 lv_obj_t *more_button=NULL;
 for(uint32_t i=0;i<lv_obj_get_child_count(sports);i++) {
  lv_obj_t *o=lv_obj_get_child(sports,i);
  if(lv_obj_has_class(o,&lv_button_class) && lv_obj_get_y(o)==height-244 && lv_obj_get_x(o)>200)more_button=o;
 }
 assert(more_button);
 lv_obj_t *row_controls[]={mode_button,prev,play,next,more_button};
 for(size_t i=0;i<5;i++) {
  lv_obj_t *o=row_controls[i];
  assert(lv_obj_get_y(o)+lv_obj_get_height(o)/2==height-220);
  assert(lv_obj_get_width(o)>=48 && lv_obj_get_height(o)>=48);
  if(i)assert(lv_obj_get_x(row_controls[i-1])+lv_obj_get_width(row_controls[i-1])<=lv_obj_get_x(o));
 }
 assert(lv_obj_get_y(motto)>lv_obj_get_y(play)+lv_obj_get_height(play)+40);

 // Re-enter after the live fixture so its source-dependent controls refresh.
 lv_screen_load(home);lv_screen_load(sports);
 lv_obj_send_event(mode_button,LV_EVENT_CLICKED,NULL);
 assert(mode_actions==1 && lv_screen_active()==sports && player_opens==0);
 assert(lv_image_get_src(lv_obj_get_child(mode_button,0))==&icon_shuffle);
 lv_obj_send_event(more_button,LV_EVENT_CLICKED,NULL);
 assert(more_actions==1 && more_anchor==more_button && lv_screen_active()==sports && player_opens==0);

 // FLOW keeps the original playback transport and a bounded row pool.
 static uint32_t cover_pixels[96*96];
 for(int y=0;y<96;y++)for(int x=0;x<96;x++)
  cover_pixels[y*96+x]=y>65 ? 0xC45A37 : (x>y+24 ? 0x233349 : 0x685877);
 static lv_image_dsc_t cover_fixture;
 cover_fixture.header.magic=LV_IMAGE_HEADER_MAGIC;
 cover_fixture.header.cf=LV_COLOR_FORMAT_XRGB8888;cover_fixture.header.w=96;cover_fixture.header.h=96;cover_fixture.header.stride=96*4;
 cover_fixture.data_size=sizeof(cover_pixels);cover_fixture.data=(const uint8_t *)cover_pixels;
 flow_test_cover=&cover_fixture;
 flow_init(&cfg);flow_open();lv_obj_t *flow=lv_screen_active();assert(flow!=sports);
 lv_obj_t *cover_box=NULL;
 for(uint32_t i=0;i<lv_obj_get_child_count(flow);i++) {
  lv_obj_t *o=lv_obj_get_child(flow,i);
  if(lv_obj_get_width(o)==96 && lv_obj_get_y(o)==(int)(cfg.top_bar_height+cfg.padding+8))cover_box=o;
 }
 assert(cover_box);lv_obj_t *borrowed_image=lv_obj_get_child(cover_box,1);
 assert(lv_image_get_src(borrowed_image)==&cover_fixture);
 // The player calls this before freeing/replacing its cover pixels, even hidden.
 lv_screen_load(home);flow_cover_update(NULL);
 assert(lv_image_get_src(borrowed_image)==NULL && lv_obj_is_hidden(borrowed_image));
 assert(!lv_obj_is_hidden(lv_obj_get_child(cover_box,0)));
 flow_open();assert(lv_image_get_src(borrowed_image)==&cover_fixture);
 screenshot(flow,height==800?"flow-lvgl":"flow-720-lvgl");
 // The "..." menu over FLOW, anchored where its ellipsis sits, with the entry
 // the online lyrics search adds. The labels mirror trackmenu_open()'s ITEMS.
 {
  int top_before=lv_obj_get_child_count(lv_layer_top());
  popover_init();
  lv_obj_t *menu_anchor=lv_obj_create(flow);
  lv_obj_remove_style_all(menu_anchor);
  lv_obj_set_pos(menu_anchor,cfg.screen_width-72,cfg.top_bar_height+cfg.padding+258-24);
  lv_obj_set_size(menu_anchor,48,48);
  lv_obj_update_layout(flow);
  static const popover_item_t flow_menu[]={
   {"trackmenu_queue",NULL,NULL},{"add_to_playlist",NULL,NULL},
   {"show_album",NULL,NULL},{"lyrics_search_online",NULL,NULL},
   {"details",NULL,NULL},{"trackmenu_playback_mode",NULL,NULL},
   {"settings",NULL,NULL},
  };
  popover_show(menu_anchor,flow_menu,7);
  lv_obj_update_layout(flow);
  lv_obj_t *veil=lv_obj_get_child(lv_layer_top(),top_before);
  harness_veil=veil;
  lv_obj_set_parent(veil,flow);
  lv_obj_update_layout(veil);
  screenshot(flow,height==800?"flow-menu-lvgl":"flow-menu-720-lvgl");
  lv_obj_set_parent(veil,lv_layer_top());
  popover_close();
  lv_obj_delete(menu_anchor);
 }
 lv_obj_t *list=NULL;
 for(uint32_t i=0;i<lv_obj_get_child_count(flow);i++) {
  lv_obj_t *o=lv_obj_get_child(flow,i);
  if(lv_obj_has_class(o,&lv_obj_class) && lv_obj_get_y(o)==(int)(cfg.top_bar_height+cfg.padding+348) && !lv_obj_is_hidden(o))list=o;
 }
 assert(list);lv_obj_t *canvas=lv_obj_get_child(list,0);assert(lv_obj_get_child_count(canvas)==8);
 lv_obj_t *lyrics_switch=NULL,*queue_switch=NULL,*words_view=NULL;
 for(uint32_t i=0;i<lv_obj_get_child_count(flow);i++) {
  lv_obj_t *o=lv_obj_get_child(flow,i);
  if(lv_obj_has_class(o,&lv_label_class)) {
   const char *label=lv_label_get_text(o);assert(strcmp(label,"FLOW"));
   if(!strcmp(label,"Текст"))lyrics_switch=o;
   if(strstr(label,"Очередь /"))queue_switch=o;
  }
  if(o!=list && lv_obj_has_class(o,&lv_obj_class) && lv_obj_get_y(o)==(int)(cfg.top_bar_height+cfg.padding+348))words_view=o;
 }
 assert(lyrics_switch && queue_switch && words_view);
 lv_obj_send_event(lyrics_switch,LV_EVENT_CLICKED,NULL);
 assert(lv_screen_active()==flow && lv_obj_is_hidden(list) && !lv_obj_is_hidden(words_view));
 lv_obj_t *words_body=lv_obj_get_child(words_view,0),*words_note=lv_obj_get_child(words_view,1);
 assert(lv_obj_get_child_count(words_body)==8 && lv_obj_is_hidden(words_note));
 bool lit=false;
 for(uint32_t i=0;i<8;i++) {
  lv_obj_t *line=lv_obj_get_child(words_body,i);
  if(!lv_obj_is_hidden(line) && !strcmp(lv_label_get_text(line),"This is the current line")) {
   lit=true;assert(lv_color_eq(lv_obj_get_style_text_color(line,0),theme()->accent));
  }
 }
 assert(lit);screenshot(flow,height==800?"flow-lyrics-lvgl":"flow-lyrics-720-lvgl");
 // Finger scrolling can browse words without jumping playback or fighting follow.
 lv_obj_send_event(words_view,LV_EVENT_SCROLL_BEGIN,NULL);lv_obj_scroll_to_y(words_view,0,LV_ANIM_OFF);
 int lyric_scroll_y=lv_obj_get_scroll_y(words_view);state.progress_current_secs=165;
 lv_tick_inc(1001);lv_timer_handler();assert(lv_obj_get_scroll_y(words_view)==lyric_scroll_y && flow_jumps==0);
 // No stale lyrics survive a new track while its asynchronous read is pending.
 test_lyrics_loaded=false;test_lyric_revision++;lv_tick_inc(1001);lv_timer_handler();
 assert(!lv_obj_is_hidden(words_note) && strstr(lv_label_get_text(words_note),"Загружаем"));
 for(uint32_t i=0;i<8;i++)assert(lv_obj_is_hidden(lv_obj_get_child(words_body,i)));
 test_lyrics_loaded=true;test_lyrics.count=0;test_lyric_revision++;lv_tick_inc(1001);lv_timer_handler();
 assert(strstr(lv_label_get_text(words_note),"Текст не найден"));
 test_lyrics.count=6;test_lyrics.synced=false;test_lyric_revision++;lv_tick_inc(1001);lv_timer_handler();
 assert(lv_obj_is_hidden(words_note));
 for(uint32_t i=0;i<6;i++)assert(lv_color_eq(lv_obj_get_style_text_color(lv_obj_get_child(words_body,i),0),theme()->text_primary));
 // A long lyric file still uses eight labels, rather than thousands of widgets.
 static lyrics_line_t long_lyrics[4000];
 for(int i=0;i<4000;i++){long_lyrics[i].ms=i*1000;long_lyrics[i].text="A lyric line";}
 test_lyrics.lines=long_lyrics;test_lyrics.count=4000;test_lyrics.synced=true;test_lyric_revision++;
 lv_tick_inc(1001);lv_timer_handler();assert(lv_obj_get_child_count(words_body)==8);
 lv_obj_send_event(words_view,LV_EVENT_SCROLL_BEGIN,NULL);lv_obj_scroll_to_y(words_view,250000,LV_ANIM_OFF);
 assert(lv_obj_get_child_count(words_body)==8);
 test_lyrics.lines=test_lyric_lines;test_lyrics.count=6;test_lyric_revision++;state.progress_current_secs=102;
 lv_obj_send_event(queue_switch,LV_EVENT_CLICKED,NULL);
 assert(!lv_obj_is_hidden(list) && lv_obj_is_hidden(words_view) && lv_screen_active()==flow);
 lv_obj_t *flow_row=lv_obj_get_child(canvas,1);
 lv_obj_send_event(flow_row,LV_EVENT_PRESSED,NULL);lv_obj_send_event(flow_row,LV_EVENT_CLICKED,NULL);
 assert(flow_jumps==1 && flow_current==1 && lv_screen_active()==flow);
 // Scrolling only browses, and a release after scrolling cannot start a song.
 lv_obj_send_event(flow_row,LV_EVENT_PRESSED,NULL);lv_obj_send_event(list,LV_EVENT_SCROLL_BEGIN,NULL);
 lv_obj_scroll_to_y(list,790000,LV_ANIM_OFF);lv_obj_send_event(flow_row,LV_EVENT_CLICKED,NULL);
 assert(flow_jumps==1 && lv_obj_get_child_count(canvas)==8);
 // A reshuffled queue invalidates the pressed row instead of playing its new occupant.
 lv_obj_send_event(flow_row,LV_EVENT_PRESSED,NULL);flow_revision++;
 lv_obj_send_event(flow_row,LV_EVENT_CLICKED,NULL);assert(flow_jumps==1);
 flow_count=0;lv_screen_load(home);lv_screen_load(flow);
 for(uint32_t i=0;i<8;i++)assert(lv_obj_is_hidden(lv_obj_get_child(canvas,i)));
 // All supported languages also reach dynamically assembled weather/FLOW/live labels.
 const char *runtime_languages[]={"Russian","English","Deutsch","Español","Français","Italiano","Nederlands","Norsk","Polski","Português BR","Ukrainian","Čeština","Chinese","Japanese"};
 lv_obj_add_state(weather_toggle,LV_STATE_CHECKED);lv_obj_send_event(weather_toggle,LV_EVENT_VALUE_CHANGED,NULL);
 for(int l=0;l<14;l++) {
  preview_language=runtime_languages[l];lv_screen_load(home);lv_tick_inc(1001);lv_timer_handler();
  assert(strstr(lv_label_get_text(lv_obj_get_child(home_body,2)),tr("zero_weather_cloudy")));
  flow_open();assert(strstr(lv_label_get_text(queue_switch),tr("trackmenu_queue")));
  assert(!strcmp(lv_label_get_text(lyrics_switch),tr("trackmenu_lyrics")));
  state.live=true;sport_open();lv_tick_inc(1001);lv_timer_handler();
  bool live_text=false;
  for(uint32_t i=0;i<lv_obj_get_child_count(sports);i++) {
   lv_obj_t *o=lv_obj_get_child(sports,i);
   if(lv_obj_has_class(o,&lv_label_class) && !strcmp(lv_label_get_text(o),tr("zero_live_badge")))live_text=true;
  }
  assert(live_text);state.live=false;
 }
 preview_language="Russian";lv_obj_remove_state(weather_toggle,LV_STATE_CHECKED);lv_obj_send_event(weather_toggle,LV_EVENT_VALUE_CHANGED,NULL);
 // Palette switches update already-built custom screens and retain queue bindings.
 flow_count=10000;flow_current=0;flow_revision++;
 int saved_classic;
 theme_set_zero(false);theme_set_accent(4);saved_classic=theme_get_accent();
 theme_set_zero(true);assert(theme_accent_count()==5);
 for(int dark=0;dark<2;dark++) {
  theme_set_dark(dark!=0);
  for(int accent=0;accent<5;accent++) {
   theme_set_accent(accent);assert(theme_get_accent()==accent);
   assert(theme_is_dark()==(dark!=0));
   assert(lv_color_eq(theme()->accent,theme_accent_preset(accent)));
   lv_screen_load(home);theme_notify_screen_shown(home);lv_obj_update_layout(home);
   assert(lv_color_eq(lv_obj_get_style_bg_color(home,0),theme()->screen_bg));
   assert(lv_color_eq(lv_obj_get_style_bg_color(playlist_button,0),theme()->surface));
   assert(lv_color_eq(lv_obj_get_style_text_color(lv_obj_get_child(playlist_button,1),0),theme()->text_primary));
   assert(lv_color_eq(lv_obj_get_style_bg_color(home_footer,0),theme()->text_primary));
   assert(lv_color_eq(lv_obj_get_style_text_color(lv_obj_get_child(home_footer,0),0),theme()->screen_bg));
   flow_open();theme_notify_screen_shown(flow);lv_obj_update_layout(flow);
   assert(lv_color_eq(lv_obj_get_style_bg_color(flow,0),theme()->screen_bg));
   lv_obj_t *first=lv_obj_get_child(canvas,0);
   assert(lv_color_eq(lv_obj_get_style_text_color(lv_obj_get_child(first,1),0),theme()->accent));
   assert(lv_color_eq(lv_obj_get_style_text_color(lv_obj_get_child(first,2),0),theme()->text_secondary));
   sport_open();theme_notify_screen_shown(sports);
   assert(lv_color_eq(lv_obj_get_style_bg_color(sports,0),theme()->screen_bg));
   assert(lv_color_eq(lv_obj_get_style_bg_color(play,0),theme()->accent));
   assert(lv_color_eq(lv_obj_get_style_image_recolor(lv_obj_get_child(back,0),0),theme()->text_primary));
   if(height==800 && accent==2) {
    lv_screen_load(home);screenshot(home,dark?"home-dark-blue":"home-light-blue");
    flow_open();screenshot(flow,dark?"flow-dark-blue":"flow-light-blue");
    sport_open();screenshot(sports,dark?"sport-dark-blue":"sport-light-blue");
   }
  }
 }
 theme_set_zero(false);assert(theme_get_accent()==saved_classic && theme_accent_count()==6);
 theme_set_zero(true);theme_set_dark(true);theme_set_accent(0);
 // Review/export set: actual rendered screens, explicitly mock playback data.
 if(height==800) {
  preview_language="English";
  lv_obj_t *english_home=lv_obj_create(NULL);lv_obj_add_style(english_home,&theme_style_screen,0);
  lv_obj_t *english_home_body=zero_home_create(english_home,&cfg,targets);
  lv_label_set_text(lyrics_switch,"Lyrics"); // same init-time label as an English device boot
  flow_count=4;flow_current=0;flow_revision++;state.progress_current_secs=102;
  test_lyrics.lines=test_lyric_lines;test_lyrics.count=6;test_lyrics.synced=true;test_lyric_revision++;
  for(uint32_t i=0;i<8;i++)lv_obj_remove_state(lv_obj_get_child(canvas,i),LV_STATE_PRESSED);
  lv_obj_add_state(weather_toggle,LV_STATE_CHECKED);lv_obj_send_event(weather_toggle,LV_EVENT_VALUE_CHANGED,NULL);
  weather_wifi=true;lv_screen_load(weather_page);lv_textarea_set_text(lv_obj_get_child(wb,1),"Lunara");
  lv_obj_send_event(lv_obj_get_child(wb,2),LV_EVENT_CLICKED,NULL);
  for(int i=0;i<150 && lv_obj_is_hidden(lv_obj_get_child(wb,4));i++){lv_tick_inc(50);lv_timer_handler();usleep(1000);}
  assert(!lv_obj_is_hidden(lv_obj_get_child(wb,4)));lv_obj_send_event(lv_obj_get_child(wb,4),LV_EVENT_CLICKED,NULL);
  lv_screen_load(english_home);
  for(int i=0;i<150 && strcmp(lv_label_get_text(lv_obj_get_child(english_home_body,0)),"+2°");i++){lv_tick_inc(50);lv_timer_handler();usleep(1000);}
  assert(!strcmp(lv_label_get_text(lv_obj_get_child(english_home_body,1)),"Lunara"));
  appearance_screen=lv_obj_create(NULL);appearance_init(&cfg);
  for(int variant=0;variant<2;variant++) {
   const char *prefix=variant?"reddit-light-blue":"reddit-dark-red";char shot[96];
   theme_set_dark(!variant);theme_set_accent(variant?2:0);
   lv_screen_load(english_home);theme_notify_screen_shown(english_home);snprintf(shot,sizeof(shot),"%s-home",prefix);screenshot(english_home,shot);
   sport_open();theme_notify_screen_shown(sports);snprintf(shot,sizeof(shot),"%s-sport",prefix);screenshot(sports,shot);
   player_layout_set(PLAYER_LAYOUT_TAPE);tape_init(&cfg);tape_open();
   snprintf(shot,sizeof(shot),"%s-tape",prefix);screenshot(lv_screen_active(),shot);
   flow_open();lv_obj_send_event(queue_switch,LV_EVENT_CLICKED,NULL);theme_notify_screen_shown(flow);
   lv_obj_scroll_to_y(list,0,LV_ANIM_OFF);snprintf(shot,sizeof(shot),"%s-flow",prefix);screenshot(flow,shot);
   lv_obj_send_event(lyrics_switch,LV_EVENT_CLICKED,NULL);
   lv_obj_send_event(words_view,LV_EVENT_SCROLL_BEGIN,NULL);lv_obj_scroll_to_y(words_view,0,LV_ANIM_OFF);
   snprintf(shot,sizeof(shot),"%s-lyrics",prefix);screenshot(flow,shot);
   lv_obj_send_event(queue_switch,LV_EVENT_CLICKED,NULL);
   lv_screen_load(appearance_screen);theme_notify_screen_shown(appearance_screen);
   snprintf(shot,sizeof(shot),"%s-appearance",prefix);screenshot(appearance_screen,shot);
  }
  preview_language="Russian";theme_set_dark(true);theme_set_accent(0);
 }
 // TAPE: the cassette, its menu, the mode chooser and the words overlay.
 {
  state.status=AUDIO_STATUS_PLAYING;state.live=false;
  state.progress_current_secs=134;state.progress_total_secs=328;
  snprintf(state.current_file,sizeof(state.current_file),"/music/Nightcall.flac");
  snprintf(state.metadata.title,sizeof(state.metadata.title),"Nightcall");
  snprintf(state.metadata.artist,sizeof(state.metadata.artist),"Kavinsky");
  test_lyrics.lines=test_lyric_lines;test_lyrics.count=6;test_lyrics.synced=true;test_lyric_revision++;
  player_layout_set(PLAYER_LAYOUT_TAPE);
  tape_init(&cfg);tape_open();lv_obj_t *tape=lv_screen_active();
  assert(tape!=flow && tape!=sports);
  lv_timer_handler();
  screenshot(tape,height==800?"tape-lvgl":"tape-720-lvgl");
  popover_init();
  lv_obj_t *tape_more=NULL;
  for(uint32_t i=0;i<lv_obj_get_child_count(tape);i++){lv_obj_t*o=lv_obj_get_child(tape,i);
   if(lv_obj_has_class(o,&lv_button_class)&&lv_obj_get_x(o)==(int)cfg.screen_width-72 &&
      lv_obj_get_y(o)==(int)cfg.screen_height-134)tape_more=o;}
  assert(tape_more);
  lv_obj_send_event(tape_more,LV_EVENT_CLICKED,NULL);
  lv_obj_update_layout(tape);
  lv_obj_set_parent(harness_veil,tape);
  lv_obj_update_layout(harness_veil);
  screenshot(tape,height==800?"tape-menu-lvgl":"tape-menu-720-lvgl");
  lv_obj_t *menu_card=lv_obj_get_child(harness_veil,0),*mode_row=NULL;
  for(uint32_t i=0;i<lv_obj_get_child_count(menu_card);i++){
   lv_obj_t *row=lv_obj_get_child(menu_card,i);
   lv_obj_t *label=lv_obj_get_child(row,0);
   if(label && lv_obj_has_class(label,&lv_label_class) &&
      !strcmp(lv_label_get_text(label),tr("trackmenu_playback_mode"))) mode_row=row;
  }
  assert(mode_row);
  lv_obj_send_event(mode_row,LV_EVENT_CLICKED,NULL);
  lv_obj_update_layout(tape);
  screenshot(tape,height==800?"tape-modes-lvgl":"tape-modes-720-lvgl");
  lv_obj_set_parent(harness_veil,lv_layer_top());
  popover_close();
  lv_indev_t *pointer=lv_indev_create();
  lv_indev_set_type(pointer,LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(pointer,read_touch);
  lv_indev_set_mode(pointer,LV_INDEV_MODE_EVENT);

  // The full progress bar takes taps. A drag retains the pointer off the bar
  // and sends the new position only when the finger is released.
  touch(pointer,132,height-204,LV_INDEV_STATE_PRESSED);
  touch(pointer,132,height-204,LV_INDEV_STATE_RELEASED);
  assert(state.progress_current_secs>80 && state.progress_current_secs<84);
  double before_drag=state.progress_current_secs;
  touch(pointer,132,height-197,LV_INDEV_STATE_PRESSED);
  touch(pointer,220,height-228,LV_INDEV_STATE_PRESSED);
  touch(pointer,348,height-234,LV_INDEV_STATE_PRESSED);
  assert(state.progress_current_secs==before_drag);
  touch(pointer,348,height-234,LV_INDEV_STATE_RELEASED);
  assert(state.progress_current_secs>244 && state.progress_current_secs<248);

  int skip_y=height-110;
  int previous_count=prevs, next_count=nexts;
  touch(pointer,132,skip_y,LV_INDEV_STATE_PRESSED);
  touch(pointer,132,skip_y,LV_INDEV_STATE_RELEASED);
  touch(pointer,348,skip_y,LV_INDEV_STATE_PRESSED);
  touch(pointer,348,skip_y,LV_INDEV_STATE_RELEASED);
  assert(prevs==previous_count+1 && nexts==next_count+1);

  state.status=AUDIO_STATUS_PAUSED;
  state.progress_current_secs=102;
  touch(pointer,348,skip_y,LV_INDEV_STATE_PRESSED);
  advance_ui(1000);
  assert(state.progress_current_secs==102);
  touch(pointer,348,skip_y,LV_INDEV_STATE_RELEASED);
  double after_forward=state.progress_current_secs;
  assert(after_forward>107 && nexts==next_count+1);

  touch(pointer,132,skip_y,LV_INDEV_STATE_PRESSED);
  advance_ui(1000);
  assert(state.progress_current_secs==after_forward);
  touch(pointer,132,skip_y,LV_INDEV_STATE_RELEASED);
  assert(state.progress_current_secs<after_forward-5 && prevs==previous_count+1);

  touch(pointer,348,skip_y,LV_INDEV_STATE_PRESSED);
  advance_ui(700);
  snprintf(state.current_file,sizeof(state.current_file),"/music/Other.flac");
  state.progress_current_secs=3;
  touch(pointer,348,skip_y,LV_INDEV_STATE_RELEASED);
  assert(state.progress_current_secs==3 && nexts==next_count+1);
  snprintf(state.current_file,sizeof(state.current_file),"/music/Nightcall.flac");
  state.status=AUDIO_STATUS_PLAYING;

  state.progress_current_secs=102;
  tape_lyrics_show();
  advance_ui(1500);
  screenshot(tape,height==800?"tape-lyrics-lvgl":"tape-lyrics-720-lvgl");

  // Give the lyrics enough rows to test follow, manual scrolling and swiping.
  char scroll_text[24][32];
  lyrics_line_t scroll_lines[24];
  for(int i=0;i<24;i++){
   snprintf(scroll_text[i],sizeof(scroll_text[i]),"Test lyric line %d",i);
   scroll_lines[i]=(lyrics_line_t){i*10000,scroll_text[i]};
  }
  test_lyrics.lines=scroll_lines;
  test_lyrics.count=24;
  test_lyric_revision++;
  lv_obj_t *words=NULL;
  for(uint32_t i=0;i<lv_obj_get_child_count(tape);i++){
   lv_obj_t *child=lv_obj_get_child(tape,i);
   if(lv_obj_get_scroll_dir(child)==LV_DIR_VER && lv_obj_get_width(child)==480) words=child;
  }
  assert(words && !lv_obj_is_hidden(words));
  advance_ui(1600);
  int followed=lv_obj_get_scroll_y(words);
  assert(followed>300);
  touch(pointer,220,425,LV_INDEV_STATE_PRESSED);
  touch(pointer,221,384,LV_INDEV_STATE_PRESSED);
  touch(pointer,221,330,LV_INDEV_STATE_PRESSED);
  touch(pointer,222,294,LV_INDEV_STATE_PRESSED);
  touch(pointer,222,294,LV_INDEV_STATE_RELEASED);
  advance_ui(1900);
  int manual=lv_obj_get_scroll_y(words);
  assert(manual>followed+60 && state.progress_current_secs==102);
  advance_ui(8000);
  assert(lv_obj_get_scroll_y(words)==followed);

  touch(pointer,130,300,LV_INDEV_STATE_PRESSED);
  touch(pointer,185,305,LV_INDEV_STATE_PRESSED);
  touch(pointer,310,306,LV_INDEV_STATE_PRESSED);
  touch(pointer,310,306,LV_INDEV_STATE_RELEASED);
  advance_ui(300);
  assert(lv_obj_is_hidden(words) && state.progress_current_secs==102);

  touch(pointer,350,283,LV_INDEV_STATE_PRESSED);
  touch(pointer,290,285,LV_INDEV_STATE_PRESSED);
  touch(pointer,180,286,LV_INDEV_STATE_PRESSED);
  touch(pointer,180,286,LV_INDEV_STATE_RELEASED);
  advance_ui(300);
  assert(!lv_obj_is_hidden(words) && lv_obj_get_x(words)==0);
  int lyrics_button_y=cfg.top_bar_height+cfg.padding+28;
  touch(pointer,100,lyrics_button_y,LV_INDEV_STATE_PRESSED);
  touch(pointer,100,lyrics_button_y,LV_INDEV_STATE_RELEASED);
  advance_ui(300);
  assert(lv_obj_is_hidden(words));

  touch(pointer,350,283,LV_INDEV_STATE_PRESSED);
  assert(!lv_obj_is_hidden(words) && lv_obj_get_x(words)==480-14);
  touch(pointer,350,283,LV_INDEV_STATE_RELEASED);
  advance_ui(300);
  assert(lv_obj_is_hidden(words));

  touch(pointer,52,lyrics_button_y,LV_INDEV_STATE_PRESSED);
  touch(pointer,52,lyrics_button_y,LV_INDEV_STATE_RELEASED);
  advance_ui(300);
  assert(!lv_obj_is_hidden(words) && lv_obj_get_x(words)==0);
  lv_indev_delete(pointer);
  test_lyrics.lines=test_lyric_lines;
  test_lyrics.count=6;
  test_lyric_revision++;
 }
 // Sport remains the same standalone view.
 sport_open();assert(lv_screen_active()==sports);
 lv_screen_load(browser_screen);card=false;lv_screen_load(music_screen);
 assert(lv_obj_is_hidden(grid));
 lv_screen_load(browser_screen);card=true;tracks=0;lv_screen_load(music_screen);
 assert(lv_obj_is_hidden(grid));
 lv_screen_load(browser_screen);tracks=20;lv_screen_load(music_screen);
 assert(!lv_obj_is_hidden(grid));
 printf("Shared skin/Classic/section grids/dialog/splash/music/Sport checks passed at 480x%d.\n",height);return 0;
}
