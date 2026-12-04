/* Exercise real live language switching, not just cold-boot tr() lookup. */
#include "lvgl/lvgl.h"
#include "src/system/core/lang.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
static char chosen[64]="Russian";
const char *config_get(const char *a,const char *b,const char *c){return !strcmp(a,"ui") && !strcmp(b,"language")?chosen:c;}
void config_set(const char *a,const char *b,const char *v){if(!strcmp(a,"ui") && !strcmp(b,"language"))snprintf(chosen,sizeof(chosen),"%s",v);}
bool config_save(void){return true;}
int main(int argc,char **argv) {
 assert(argc==3);lv_init();lv_display_create(480,800);lang_init(argv[1]);
 lv_obj_t *home=lv_label_create(lv_screen_active());lv_label_set_text(home,tr("queue_now_playing"));
 assert(!strcmp(lv_label_get_text(home),"Сейчас играет"));
 const char *keys[128]={"zero_home_title","zero_home_hint","zero_home_add","zero_home_reset","zero_home_choose","zero_home_swap_hint","zero_home_up","zero_home_down","zero_home_remove"};
 int key_count=9;static char extra_keys[64][96];FILE *manifest=fopen(argv[2],"r");assert(manifest);
 int live_count=9,all_count=0;const char *all_keys[64];
 // Only init-time labels go through relabel_tree; statuses/fragments are
 // translated again when their existing UI refresh/worker callback paints.
 const char *static_keys[]={"zero_sport","zero_weather","zero_weather_enabled","zero_weather_search","zero_weather_help","zero_weather_credits","zero_weather_update_now"};
 for(int i=0;i<64 && fgets(extra_keys[i],sizeof(extra_keys[i]),manifest);i++) {
  extra_keys[i][strcspn(extra_keys[i],"\r\n")]=0;all_keys[all_count++]=extra_keys[i];
  for(size_t d=0;d<sizeof(static_keys)/sizeof(static_keys[0]);d++)if(!strcmp(extra_keys[i],static_keys[d]))keys[live_count++]=extra_keys[i];
 }
 key_count=live_count;
 fclose(manifest);
 lv_obj_t *labels[128];for(int i=0;i<key_count;i++){labels[i]=lv_label_create(lv_screen_active());lv_label_set_text(labels[i],tr(keys[i]));}

 assert(lang_set("English"));
 printf("Live Russian -> English home label: %s\n",lv_label_get_text(home));fflush(stdout);
 assert(!strcmp(lv_label_get_text(home),"NOW PLAYING"));
 for(int i=0;i<2;i++) {
  assert(lang_set("Russian"));assert(!strcmp(lv_label_get_text(home),"Сейчас играет"));
  assert(lang_set("English"));assert(!strcmp(lv_label_get_text(home),"NOW PLAYING"));
 }
 const char *languages[MAX_LANGUAGES];int count=lang_list(languages);assert(count==14);
 for(int l=0;l<count;l++) {
  assert(lang_set("Russian"));assert(lang_set(languages[l]));
  for(int i=0;i<all_count;i++)assert(strcmp(tr(all_keys[i]),all_keys[i]));
  for(int i=0;i<key_count;i++) {
   const char *expected=tr(keys[i]);assert(strcmp(expected,keys[i]));
   if(strcmp(lv_label_get_text(labels[i]),expected)){fprintf(stderr,"Language %s, key %s: got %s, expected %s\n",languages[l],keys[i],lv_label_get_text(labels[i]),expected);return 1;}
  }
 }
 puts("Static UI language switches and all ZERO translation lookups passed for all 14 languages.");return 0;
}
