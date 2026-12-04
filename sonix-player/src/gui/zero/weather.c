#include "weather.h"
#include "weather_data.h"
#include "design.h"
#include "dotfont.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/core/utils.h"
#include "src/system/device/power.h"
#include "src/system/net/wifi.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Single short-lived worker, bounded HTTP bodies. No network on the LVGL thread,
 * no wakeups to fetch weather with the screen off or the home page hidden. */
static lv_obj_t *home_root,*temperature,*location,*age,*symbol;
static lv_obj_t *page,*toggle,*field,*status,*result_rows[ZERO_WEATHER_CITIES];
static keyboard_t *keyboard;
static lv_timer_t *timer;
static zero_weather_city_t city,results[ZERO_WEATHER_CITIES];
static zero_weather_value_t value;
static bool enabled=true,have_value,search_pending,fetch_failed;
static unsigned generation;
static uint32_t last_attempt;
static bool attempted,was_connected,refresh_pending,manual_refresh,weather_fetching;
static char query[192];

typedef struct {
 bool search,ok;
 unsigned generation;
 char query[192],language[4];
 zero_weather_city_t city,cities[ZERO_WEATHER_CITIES];
 zero_weather_value_t value;
 int count;
} weather_job_t;
static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
static weather_job_t completed;
static bool busy,done;
static void caption(lv_obj_t *label,const char *text){if(strcmp(lv_label_get_text(label),text))lv_label_set_text(label,text);}
static void save_city(void) {
 char number[48];
 config_set("zero_weather","city",city.name);
 snprintf(number,sizeof(number),"%.5f",city.latitude);config_set("zero_weather","latitude",number);
 snprintf(number,sizeof(number),"%.5f",city.longitude);config_set("zero_weather","longitude",number);
 config_set_int("zero_weather","updated",0);config_save();
}
static const char *weather_mark(void) {
 if(!have_value)return "--";
 if(value.code==0)return tr(value.day?"zero_weather_clear":"zero_weather_night");
 if(value.code<=3)return tr("zero_weather_cloudy");
 if(value.code<=48)return tr("zero_weather_fog");
 if((value.code>=71 && value.code<=77) || value.code==85 || value.code==86)return tr("zero_weather_snow");
 if(value.code>=95)return tr("zero_weather_storm");
 return tr("zero_weather_rain");
}
static void draw_symbol(lv_event_t *e) {
 lv_obj_t *o=lv_event_get_target(e);lv_area_t a;lv_obj_get_coords(o,&a);
 lv_layer_t *layer=lv_event_get_layer(e);
 bool sunny=have_value && value.code==0;
 lv_draw_rect_dsc_t d;lv_draw_rect_dsc_init(&d);d.bg_opa=LV_OPA_COVER;
 d.bg_color=theme_zero_color(ZERO_WHITE);d.radius=LV_RADIUS_CIRCLE;
 if(sunny) { // central dot and eight dotted rays
  lv_area_t c={a.x1+14,a.y1+14,a.x1+27,a.y1+27};lv_draw_rect(layer,&d,&c);
  for(int k=0;k<8;k++) {
   int x=a.x1+19+(int)(18*cos(k*3.141592653589793/4));
   int y=a.y1+19+(int)(18*sin(k*3.141592653589793/4));
   lv_area_t r={x,y,x+3,y+3};lv_draw_rect(layer,&d,&r);
  }
 } else { // cloud outlined with a small dot-matrix curve
  const int pts[][2]={{2,23},{5,16},{11,14},{14,7},{22,5},{29,9},{31,16},{38,18},{40,25},{36,30},{28,31},{20,31},{12,31},{5,29}};
  for(size_t i=0;i<sizeof(pts)/sizeof(pts[0]);i++) {
   lv_area_t r={a.x1+pts[i][0],a.y1+pts[i][1],a.x1+pts[i][0]+2,a.y1+pts[i][1]+2};lv_draw_rect(layer,&d,&r);
  }
  if(have_value && value.code>=51) {
   d.bg_color=theme_zero_color(ZERO_RED);
   for(int i=0;i<3;i++){lv_area_t r={a.x1+10+i*11,a.y1+38,a.x1+12+i*11,a.y1+40};lv_draw_rect(layer,&d,&r);}
  }
 }
}
static void paint(void) {
 if(!home_root)return;
 lv_obj_set_hidden(temperature,!enabled);lv_obj_set_hidden(location,!enabled);
 lv_obj_set_hidden(age,!enabled);lv_obj_set_hidden(symbol,!enabled);
 if(!enabled)return;
 char text[160];
 if(have_value)snprintf(text,sizeof(text),"%+.0f°",value.temperature);
 else snprintf(text,sizeof(text),"--°");
 caption(temperature,text);caption(location,city.name);
 if(have_value) {
  struct tm t;localtime_r(&value.observed,&t);
  time_t now=time(NULL);struct tm today;localtime_r(&now,&today);
  bool same_day=t.tm_year==today.tm_year && t.tm_yday==today.tm_yday;
  if(same_day) snprintf(text,sizeof(text),"%s · %s %02d:%02d",weather_mark(),tr("zero_weather_updated_at"),t.tm_hour,t.tm_min);
  else snprintf(text,sizeof(text),"%s · %s %02d.%02d %02d:%02d",weather_mark(),tr("zero_weather_updated"),t.tm_mday,t.tm_mon+1,t.tm_hour,t.tm_min);
 } else snprintf(text,sizeof(text),"%s",fetch_failed?tr("zero_weather_failed"):tr("zero_weather_connect"));
 if(weather_fetching)snprintf(text,sizeof(text),"%s · %s",weather_mark(),tr("zero_weather_updating"));
 else if(fetch_failed && have_value) {
  struct tm t;localtime_r(&value.observed,&t);
  snprintf(text,sizeof(text),"%s · %s %02d:%02d",tr("zero_weather_failed"),tr("zero_weather_data_from"),t.tm_hour,t.tm_min);
 }
 caption(age,text);
 static int painted_code=-2;static bool painted_day;
 int code=have_value?value.code:-1;
 if(painted_code!=code || painted_day!=value.day){painted_code=code;painted_day=value.day;lv_obj_invalidate(symbol);}
}
static void *worker(void *arg) {
 weather_job_t *j=arg;thread_be_background("weather");
 if(j->search){j->count=zero_weather_find(j->query,j->language,j->cities,ZERO_WEATHER_CITIES);j->ok=j->count>=0;}
 else j->ok=zero_weather_fetch(&j->city,&j->value);
 pthread_mutex_lock(&mutex);completed=*j;done=true;pthread_mutex_unlock(&mutex);
 free(j);return NULL;
}
static const char *geocoding_language(void) {
 static const struct {const char *name,*code;} codes[]={
  {"Russian","ru"},{"English","en"},{"Deutsch","de"},{"Español","es"},
  {"Français","fr"},{"Italiano","it"},{"Nederlands","nl"},{"Norsk","no"},
  {"Polski","pl"},{"Português BR","pt"},{"Ukrainian","uk"},{"Čeština","cs"},
  {"Chinese","zh"},{"Japanese","ja"}
 };
 for(size_t i=0;i<sizeof(codes)/sizeof(codes[0]);i++)if(!strcmp(lang_current(),codes[i].name))return codes[i].code;
 return "en";
}
static bool start(bool search) {
 weather_job_t *j=calloc(1,sizeof(*j));if(!j)return false;
 j->search=search;j->generation=generation;j->city=city;
 snprintf(j->language,sizeof(j->language),"%s",geocoding_language());
 snprintf(j->query,sizeof(j->query),"%s",query);
 pthread_mutex_lock(&mutex);bool in_use=busy;if(!in_use)busy=true;pthread_mutex_unlock(&mutex);
 if(in_use){free(j);return false;}
 pthread_t t;
 if(pthread_create(&t,NULL,worker,j)) {
  pthread_mutex_lock(&mutex);busy=false;pthread_mutex_unlock(&mutex);free(j);return false;
 }
 if(!search)weather_fetching=true;
 pthread_detach(t);return true;
}
static void tick(lv_timer_t *unused) {
 (void)unused;
 weather_job_t j;bool ready=false;
 pthread_mutex_lock(&mutex);
 if(done){j=completed;ready=true;done=false;busy=false;}
 pthread_mutex_unlock(&mutex);
 if(ready && !j.search)weather_fetching=false;
 if(ready && j.generation==generation) {
  if(j.search && status) {
   caption(status,!j.ok?tr("zero_weather_no_reply"):j.count?tr("zero_weather_choose"):tr("zero_weather_not_found"));
   for(int i=0;i<ZERO_WEATHER_CITIES;i++) {
    lv_obj_set_hidden(result_rows[i],!j.ok || i>=j.count);
    if(j.ok && i<j.count) {
     results[i]=j.cities[i];char name[280];
     snprintf(name,sizeof(name),"%s · %s · %s",results[i].name,results[i].region,results[i].country);
     lv_label_set_text(settingsrow_name_label(result_rows[i]),name);
    }
   }
  } else if(!j.search && enabled) {
   fetch_failed=!j.ok;
   if(status && !search_pending && page && lv_screen_active()==page)
    caption(status,j.ok?tr("zero_weather_done"):tr("zero_weather_retry"));
   if(j.ok) {
   value=j.value;have_value=true;
   char number[32];snprintf(number,sizeof(number),"%.1f",value.temperature);
   config_set("zero_weather","temperature",number);
   config_set_int("zero_weather","code",value.code);
   config_set_bool("zero_weather","day",value.day);
   config_set_int("zero_weather","updated",(long)value.observed);config_save();
   }
  }
 }
 paint();
 if(!power_screen_is_on())return;
 wifi_status_t wifi;wifi_get_status(&wifi);
 bool connected=wifi.state==WIFI_STATE_CONNECTED;
 if(connected && !was_connected){refresh_pending=true;attempted=false;}
 was_connected=connected;
 if(!connected) {
  if(search_pending && status)caption(status,tr("zero_weather_search_wifi"));
  return;
 }
 if(search_pending) {if(start(true))search_pending=false;return;}
 bool home_visible=home_root && !lv_obj_is_hidden(home_root) && lv_obj_get_screen(home_root)==lv_screen_active() && !player_sheet_is_open();
 bool stale=!have_value || time(NULL)<value.observed || time(NULL)-value.observed>=1800;
 bool weather_visible=page && lv_screen_active()==page;
 uint32_t delay=fetch_failed?60000:1800000;
 if(enabled && theme_is_zero() && (home_visible || (weather_visible && (manual_refresh || fetch_failed))) && (refresh_pending || stale || fetch_failed) && (!attempted || lv_tick_elaps(last_attempt)>=delay)) {
  if(start(false)){attempted=true;refresh_pending=false;manual_refresh=false;last_attempt=lv_tick_get();paint();}
 }
}
static void init(void) {
 if(timer)return;
 enabled=config_get_bool("zero_weather","enabled",true);
 snprintf(city.name,sizeof(city.name),"%s",config_get("zero_weather","city",tr("zero_weather_default_city")));
 city.latitude=strtod(config_get("zero_weather","latitude","55.67719"),NULL);
 city.longitude=strtod(config_get("zero_weather","longitude","37.89322"),NULL);
 if(!isfinite(city.latitude) || fabs(city.latitude)>90 || !isfinite(city.longitude) || fabs(city.longitude)>180) {
  city.latitude=55.67719;city.longitude=37.89322;snprintf(city.name,sizeof(city.name),"%s",tr("zero_weather_default_city"));
 }
 value.observed=(time_t)config_get_int("zero_weather","updated",0);
 value.temperature=strtod(config_get("zero_weather","temperature","nan"),NULL);
 value.code=(int)config_get_int("zero_weather","code",-1);value.day=config_get_bool("zero_weather","day",true);
 have_value=value.observed>0 && isfinite(value.temperature) && value.code>=0 && value.code<=99;
 timer=lv_timer_create(tick,1000,NULL);power_pause_in_standby(timer);
}
static void open_settings(lv_event_t *e){(void)e;if(page && !switcher_back_drag_active())switch_screen(page);}
static lv_obj_t *home_label(lv_obj_t *p,int x,int y,int w,const lv_font_t *font,uint32_t color) {
 lv_obj_t *l=lv_label_create(p);lv_obj_set_pos(l,x,y);lv_obj_set_width(l,w);
 lv_obj_set_style_text_font(l,font,0);theme_zero_style(l,LV_STYLE_TEXT_COLOR,color,0);
 lv_label_set_long_mode(l,LV_LABEL_LONG_DOT);return l;
}
void zero_weather_home(lv_obj_t *parent,gui_config_t *cfg) {
 init();home_root=parent;
 temperature=home_label(parent,24,18,140,&zero_font_dot,ZERO_WHITE);
 location=home_label(parent,24,57,cfg->screen_width-110,&font_ui_24,ZERO_WHITE);
 age=home_label(parent,24,99,cfg->screen_width-120,&font_ui_16,ZERO_GREY);
 symbol=lv_obj_create(parent);lv_obj_remove_style_all(symbol);lv_obj_set_size(symbol,44,44);
 lv_obj_set_pos(symbol,cfg->screen_width-72,20);lv_obj_set_scrollable(symbol,false);
 lv_obj_add_event_cb(symbol,draw_symbol,LV_EVENT_DRAW_MAIN,NULL);
 lv_obj_t *parts[]={temperature,location,age,symbol};
 for(size_t i=0;i<4;i++){lv_obj_set_clickable(parts[i],true);lv_obj_add_event_cb(parts[i],open_settings,LV_EVENT_CLICKED,NULL);}
 paint();
}
static void toggle_cb(lv_event_t *e) {
 (void)e;enabled=lv_obj_has_state(toggle,LV_STATE_CHECKED);generation++;
 attempted=false;config_set_bool("zero_weather","enabled",enabled);config_save();paint();
}
static void select_cb(lv_event_t *e) {
 if(switcher_back_drag_active())return;
 int i=(int)(intptr_t)lv_event_get_user_data(e);city=results[i];generation++;
 have_value=false;fetch_failed=false;attempted=false;search_pending=false;save_city();paint();
 lv_textarea_set_text(field,city.name);caption(status,tr("zero_weather_saved"));
 for(int k=0;k<ZERO_WEATHER_CITIES;k++)lv_obj_set_hidden(result_rows[k],true);
 keyboard_set_visible(keyboard,false);keyboard_show_caret(field,false);
}
static void search_cb(lv_event_t *e) {
 (void)e;if(switcher_back_drag_active())return;
 const char *name=lv_textarea_get_text(field);
 if(strlen(name)<2)return;
 snprintf(query,sizeof(query),"%s",name);generation++;search_pending=true;
 for(int i=0;i<ZERO_WEATHER_CITIES;i++)lv_obj_set_hidden(result_rows[i],true);
 keyboard_set_visible(keyboard,false);keyboard_show_caret(field,false);
 caption(status,tr("zero_weather_searching"));
}
static void update_cb(lv_event_t *e) {
 (void)e;if(switcher_back_drag_active())return;
 if(!enabled){caption(status,tr("zero_weather_enable_first"));return;}
 refresh_pending=true;manual_refresh=true;attempted=false;fetch_failed=false;
 wifi_status_t wifi;wifi_get_status(&wifi);
 caption(status,wifi.state==WIFI_STATE_CONNECTED?tr("zero_weather_updating_weather"):tr("zero_weather_update_wifi"));
 tick(NULL);
}
static void edit_cb(lv_event_t *e){(void)e;keyboard_set_visible(keyboard,true);keyboard_show_caret(field,true);lv_obj_add_state(field,LV_STATE_FOCUSED);}
static void shown_cb(lv_event_t *e){(void)e;lv_textarea_set_text(field,city.name);keyboard_set_visible(keyboard,false);keyboard_show_caret(field,false);}
void zero_weather_settings(lv_obj_t *parent,gui_config_t *cfg) {
 init();page=lv_obj_create(NULL);lv_obj_add_style(page,&theme_style_screen,0);
 lv_obj_t *body=settingsrow_page(page,cfg,tr("zero_weather"));
 settingsrow_toggle(body,tr("zero_weather_enabled"),&toggle,toggle_cb);
 if(enabled)lv_obj_add_state(toggle,LV_STATE_CHECKED);
 field=lv_textarea_create(body);lv_obj_set_width(field,lv_pct(100));lv_textarea_set_one_line(field,true);
 lv_textarea_set_max_length(field,60);lv_textarea_set_text(field,city.name);
 lv_obj_add_style(field,&theme_style_card,0);lv_obj_add_style(field,&theme_style_text,0);
 lv_obj_set_style_text_font(field,&font_ui_24,0);keyboard_style_caret(field);
 lv_obj_add_event_cb(field,edit_cb,LV_EVENT_CLICKED,NULL);
 settingsrow_action(body,tr("zero_weather_search"),search_cb,NULL);
 status=lv_label_create(body);lv_obj_set_width(status,lv_pct(100));
 lv_obj_add_style(status,&theme_style_text_dim,0);lv_obj_set_style_text_font(status,&font_ui_18,0);
 lv_label_set_long_mode(status,LV_LABEL_LONG_WRAP);
 lv_label_set_text(status,tr("zero_weather_help"));
 for(int i=0;i<ZERO_WEATHER_CITIES;i++) {
  result_rows[i]=settingsrow_action(body,"",select_cb,(void *)(intptr_t)i);
  settingsrow_name_lines(result_rows[i],3);lv_obj_set_hidden(result_rows[i],true);
 }
 lv_obj_t *note=lv_label_create(body);lv_obj_set_width(note,lv_pct(100));lv_label_set_long_mode(note,LV_LABEL_LONG_WRAP);
 lv_obj_add_style(note,&theme_style_text_dim,0);lv_obj_set_style_text_font(note,&font_ui_16,0);
 lv_label_set_text(note,tr("zero_weather_credits"));
 settingsrow_action(body,tr("zero_weather_update_now"),update_cb,NULL);
 keyboard=keyboard_create(page,cfg->screen_width,280,field,NULL,tr("zero_weather_search"),search_cb,NULL);
 keyboard_set_visible(keyboard,false);keyboard_show_caret(field,false);
 lv_obj_add_event_cb(page,shown_cb,LV_EVENT_SCREEN_LOADED,NULL);switcher_attach_back_gesture(page);
 settingsrow_action(parent,tr("zero_weather"),open_settings,NULL);
}
