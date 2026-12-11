#ifndef SONIX_ZERO_TAPE_H
#define SONIX_ZERO_TAPE_H

#include "src/gui/shell/gui.h"

// TAPE: a cassette drawn from primitives over the existing playback, with the
// transport, the queue menu and a lyrics overlay. Reels redraw on a timer of
// their own, and only while the sound is playing on a visible screen.
void tape_init(gui_config_t *cfg);
void tape_open(void);
// True while TAPE is the page on screen: the lyrics search asks.
bool tape_is_visible(void);
// Brings the words overlay up, for a search started from its menu.
void tape_lyrics_show(void);
// Leaves TAPE for the page it was opened from, for a switch to another view.
void tape_close(void);

#endif /* SONIX_ZERO_TAPE_H */
