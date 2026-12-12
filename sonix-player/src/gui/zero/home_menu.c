#include "home_menu.h"
#include "src/system/core/config.h"
#include <stdio.h>
#include <string.h>

static const struct {const char *id,*tag;} options[ZERO_HOME_OPTION_COUNT]={
 {"music","music"},{"playlists","playlists"},{"wireless","wireless"},{"audiobooks","audiobooks"},
 {"more","more"},{"settings","settings"},{"streaming","streaming"},{"all","music_all_tracks"},
 {"albums","albums"},{"artists","artists"},{"favourites","favourites"},{"folders","music_browse"},
 {"bluetooth","bluetooth"},{"wifi","wi_fi"},{"album_artists","music_album_artists"},
 {"genres","music_genres"},{"years","music_year"},{"most_played","music_most_played"},
 {"subsonic","subsonic"}
};
static const char *defaults="music,playlists,wireless,audiobooks,more,settings";
static zero_home_item_t items[ZERO_HOME_MAX];
static int count;
static bool initialized;
static void (*changed)(void);
static int find(zero_home_item_t item){for(int i=0;i<count;i++)if(items[i]==item)return i;return -1;}
static void parse(const char *text) {
 count=0;
 for(const char *p=text;*p && count<ZERO_HOME_MAX;) {
  const char *end=strchr(p,',');if(!end)end=p+strlen(p);
  const char *start=p;while(start<end && (*start==' ' || *start=='\t'))start++;
  const char *trim=end;while(trim>start && (trim[-1]==' ' || trim[-1]=='\t'))trim--;
  for(int i=0;i<ZERO_HOME_OPTION_COUNT;i++)if(strlen(options[i].id)==(size_t)(trim-start) && !strncmp(options[i].id,start,(size_t)(trim-start))) {
   if(find((zero_home_item_t)i)<0)items[count++]=(zero_home_item_t)i;
   break;
  }
  p=*end?end+1:end;
 }
}
void zero_home_menu_init(void) {
 const char *saved=config_get("zero_home","tiles",defaults);if(!saved)saved=defaults;
 parse(saved);
 // An explicitly empty menu is valid; invalid legacy/corrupt IDs use defaults.
 if(!count && saved[0])parse(defaults);
 initialized=true;
}
static void ensure(void){if(!initialized)zero_home_menu_init();}
static void save(void) {
 char saved[192]={0};size_t used=0;
 for(int i=0;i<count;i++)used+=(size_t)snprintf(saved+used,sizeof(saved)-used,"%s%s",i?",":"",options[items[i]].id);
 config_set("zero_home","tiles",saved);config_save();if(changed)changed();
}
int zero_home_menu_count(void){ensure();return count;}
zero_home_item_t zero_home_menu_at(int position){ensure();return position>=0 && position<count?items[position]:ZERO_HOME_OPTION_COUNT;}
const char *zero_home_menu_tag(zero_home_item_t item){return item>=0 && item<ZERO_HOME_OPTION_COUNT?options[item].tag:"";}
bool zero_home_menu_set(int position,zero_home_item_t item) {
 ensure();if(position<0 || position>count || position>=ZERO_HOME_MAX || item<0 || item>=ZERO_HOME_OPTION_COUNT)return false;
 int other=find(item);
 if(other==position)return true;
 if(other>=0) {
  if(position==count)return false;
  zero_home_item_t old=items[position];items[position]=item;items[other]=old;
 } else {items[position]=item;if(position==count)count++;}
 save();return true;
}
bool zero_home_menu_remove(int position) {
 ensure();if(position<0 || position>=count)return false;
 for(int i=position;i<count-1;i++)items[i]=items[i+1];count--;save();return true;
}
bool zero_home_menu_move(int from,int to) {
 ensure();if(from<0 || from>=count || to<0 || to>=count)return false;
 if(from==to)return true;
 zero_home_item_t item=items[from];
 if(from<to)for(int i=from;i<to;i++)items[i]=items[i+1];else for(int i=from;i>to;i--)items[i]=items[i-1];
 items[to]=item;save();return true;
}
void zero_home_menu_reset(void){ensure();parse(defaults);save();}
void zero_home_menu_on_change(void (*callback)(void)){changed=callback;}
