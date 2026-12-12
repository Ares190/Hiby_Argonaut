#ifndef SEARCH_H
#define SEARCH_H

#include "src/gui/shell/gui.h"

#include "lvgl/lvgl.h"

// The search page: a text field with the on-screen keyboard, results grouped
// under Tracks / Albums / Artists as the query is typed. Opened from the
// magnifier button on the Music page.
extern lv_obj_t *search_screen;

// Which of the three result lists the page starts on, for a list that offers
// its own way in: Albums opens on albums, Artists on artists, and the track
// lists on tracks.
#define SEARCH_CATEGORY_TRACKS 0
#define SEARCH_CATEGORY_ALBUMS 1
#define SEARCH_CATEGORY_ARTISTS 2

void search_init(gui_config_t *cfg);
void search_open(void);

// The same page, with `category` (one of the SEARCH_CATEGORY_ values above)
// already the one showing. With a query still standing from an earlier visit
// that category's hits come up; otherwise the choice is only remembered for
// the search about to be typed.
void search_open_category(int category);

#endif // SEARCH_H
