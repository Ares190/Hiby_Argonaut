/* Standalone persistence/capacity checks for the menu model. */
#include "src/gui/zero/home_menu.h"
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
static char saved[1024];static bool present;static int saves,changes;
const char *config_get(const char *section,const char *key,const char *fallback){assert(!strcmp(section,"zero_home") && !strcmp(key,"tiles"));return present?saved:fallback;}
void config_set(const char *section,const char *key,const char *value){assert(!strcmp(section,"zero_home") && !strcmp(key,"tiles"));snprintf(saved,sizeof(saved),"%s",value);present=true;}
bool config_save(void){saves++;return true;}
static void changed(void){changes++;}
static void valid(void){int n=zero_home_menu_count();assert(n>=0 && n<=6);for(int i=0;i<n;i++){assert(zero_home_menu_at(i)<ZERO_HOME_OPTION_COUNT);for(int j=0;j<i;j++)assert(zero_home_menu_at(i)!=zero_home_menu_at(j));}}
int main(void) {
 zero_home_menu_init();zero_home_menu_on_change(changed);assert(zero_home_menu_count()==6);
 assert(zero_home_menu_at(1)==ZERO_HOME_PLAYLISTS && zero_home_menu_at(5)==ZERO_HOME_SETTINGS);
 assert(!zero_home_menu_set(6,ZERO_HOME_ALBUMS));assert(saves==0);
 assert(zero_home_menu_set(1,ZERO_HOME_ALBUMS));assert(zero_home_menu_count()==6);
 assert(zero_home_menu_set(2,ZERO_HOME_ALBUMS));assert(zero_home_menu_at(1)==ZERO_HOME_WIRELESS && zero_home_menu_at(2)==ZERO_HOME_ALBUMS);valid();
 assert(zero_home_menu_remove(5));assert(zero_home_menu_count()==5);
 assert(zero_home_menu_set(5,ZERO_HOME_FAVOURITES));assert(zero_home_menu_count()==6);
 assert(zero_home_menu_move(5,0));assert(zero_home_menu_at(0)==ZERO_HOME_FAVOURITES);valid();
 zero_home_item_t before[6];for(int i=0;i<6;i++)before[i]=zero_home_menu_at(i);
 zero_home_menu_init();for(int i=0;i<6;i++)assert(zero_home_menu_at(i)==before[i]);
 assert(changes==saves);
 snprintf(saved,sizeof(saved),"albums,albums,unknown, wifi,artists,folders,favourites,music,streaming");zero_home_menu_init();valid();assert(zero_home_menu_count()==6 && zero_home_menu_at(1)==ZERO_HOME_WIFI && zero_home_menu_at(5)==ZERO_HOME_MUSIC);
 snprintf(saved,sizeof(saved),"unknown,old_version");zero_home_menu_init();assert(zero_home_menu_count()==6 && zero_home_menu_at(5)==ZERO_HOME_SETTINGS);
 saved[0]=0;zero_home_menu_init();assert(zero_home_menu_count()==0 && zero_home_menu_at(0)==ZERO_HOME_OPTION_COUNT);
 assert(!zero_home_menu_remove(0));assert(zero_home_menu_set(0,ZERO_HOME_MUSIC));assert(!zero_home_menu_set(1,ZERO_HOME_MUSIC));
 assert(!zero_home_menu_move(0,5));assert(!zero_home_menu_set(-1,ZERO_HOME_MUSIC));assert(!zero_home_menu_set(0,(zero_home_item_t)-1));valid();
 zero_home_menu_reset();assert(zero_home_menu_count()==6 && zero_home_menu_at(1)==ZERO_HOME_PLAYLISTS);assert(saves==changes);
 puts("Home menu persistence, uniqueness, ordering and strict six-tile limit passed.");return 0;
}
