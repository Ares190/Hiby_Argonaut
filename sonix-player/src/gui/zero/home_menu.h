#pragma once
#include <stdbool.h>
#define ZERO_HOME_MAX 6

typedef enum {
 ZERO_HOME_MUSIC, ZERO_HOME_PLAYLISTS, ZERO_HOME_WIRELESS, ZERO_HOME_AUDIOBOOKS,
 ZERO_HOME_MORE, ZERO_HOME_SETTINGS, ZERO_HOME_STREAMING, ZERO_HOME_ALL_TRACKS,
 ZERO_HOME_ALBUMS, ZERO_HOME_ARTISTS, ZERO_HOME_FAVOURITES, ZERO_HOME_FOLDERS,
 ZERO_HOME_BLUETOOTH, ZERO_HOME_WIFI, ZERO_HOME_ALBUM_ARTISTS, ZERO_HOME_GENRES,
 ZERO_HOME_YEARS, ZERO_HOME_MOST_PLAYED, ZERO_HOME_SUBSONIC, ZERO_HOME_OPTION_COUNT
} zero_home_item_t;
// Stable IDs are persisted, never translated labels or screen pointers.
void zero_home_menu_init(void);
int zero_home_menu_count(void);
zero_home_item_t zero_home_menu_at(int position);
const char *zero_home_menu_tag(zero_home_item_t item);
bool zero_home_menu_set(int position,zero_home_item_t item);
bool zero_home_menu_remove(int position);
bool zero_home_menu_move(int from,int to);
void zero_home_menu_reset(void);
void zero_home_menu_on_change(void (*callback)(void));
