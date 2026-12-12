#ifndef SUBSONICDL_H
#define SUBSONICDL_H

#include <stdbool.h>
#include <stddef.h>

#include "src/system/streaming/subsonic.h"

// Subsonic tracks kept on the card for good, as ordinary files:
//
//   <card>/Music/Subsonic/<artist>/<album>/<NN> - <title>.<ext>
//
// with the album's cover beside them as cover.jpg and a "<file>.tags" sidecar
// in the format metadata.c already reads, so the local library shows the right
// title, artist and album.
//
// Unlike subsoniccache.h nothing here is ever pruned or emptied: these are the
// user's files. One download at a time, on a thread of its own, written under a
// hidden ".name.part" and renamed when complete.

#define SUBSONICDL_FOLDER "Music/Subsonic"

typedef enum {
	SUBSONICDL_IDLE,
	SUBSONICDL_RUNNING,
	SUBSONICDL_DONE,
	SUBSONICDL_FAILED,
	SUBSONICDL_CANCELLED,
} subsonicdl_state_t;

// <card>/Music/Subsonic, or "" when there is no card.
const char *subsonicdl_root(void);

// Where `song` would be saved. False when there is no card. Says nothing about
// whether the file exists.
bool subsonicdl_path(const subsonic_song_t *song, char *out, size_t size);

// Whether that file is already on the card.
bool subsonicdl_exists(const subsonic_song_t *song);

// Adds one track to the download queue. False when there is no card or the
// track is already there. A download already running is not a reason to
// refuse: the track waits behind it.
bool subsonicdl_start(const subsonic_song_t *song);

// Adds a batch (an album, a playlist, a search result) to the queue. Tracks
// already on the card are skipped. Returns how many were actually queued.
int subsonicdl_enqueue(const subsonic_song_t *songs, int count);

// How many tracks are waiting or downloading, and how the current run has
// gone so far. All safe to call from the GUI thread.
int subsonicdl_pending(void);
int subsonicdl_completed(void);
int subsonicdl_failed(void);

// The title of the track being written now, or "" when nothing is.
bool subsonicdl_current_title(char *out, size_t size);

// Cancels the current download and throws away everything still waiting.
void subsonicdl_cancel_all(void);

// True when `path` is inside the Music/Subsonic folder.
bool subsonicdl_owns(const char *path);

// Stops the running download and deletes what it wrote. Returns at once; the
// state becomes SUBSONICDL_CANCELLED when the thread has wound up.
void subsonicdl_cancel(void);

// The state, with the bytes written and the size the server announced (0 when
// it did not say). Either pointer may be NULL.
subsonicdl_state_t subsonicdl_state(long long *done, long long *total);

// Back to SUBSONICDL_IDLE after a finished, failed or cancelled download has
// been reported.
void subsonicdl_acknowledge(void);

// True while a download holds the network.
bool subsonicdl_busy(void);

// Called from the download thread when a download ends. Bounce to the GUI
// thread before touching LVGL.
void subsonicdl_set_done_cb(void (*cb)(bool ok, const char *path));

// Turns a title into a file or folder name the card accepts. Reuses the rule
// the podcast downloads use, so both write the same names for the same input.
void subsonicdl_safe_name(const char *title, const char *fallback, char *out, size_t size);

#endif /* SUBSONICDL_H */
