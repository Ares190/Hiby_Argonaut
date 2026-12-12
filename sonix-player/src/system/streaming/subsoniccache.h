#ifndef SUBSONICCACHE_H
#define SUBSONICCACHE_H

#include <stdbool.h>
#include <stddef.h>

#include "src/system/streaming/subsonic.h"

// Subsonic tracks downloaded to the card and then played like any other file.
//
// The twin of qobuzcache.h and tidalcache.h, and the reasons are the same: the
// decoder wants a path, seeking needs to go backwards, and a file on disk makes
// the queue, the equaliser and the progress bar work with no extra code. See
// qobuzcache.h for the full reasoning.
//
// One difference: Subsonic identifies a track with an opaque string, not a
// number, and that string may contain anything. The file name is therefore a
// stable 64-bit hash of the identifier, written as sixteen hex digits; the
// identifier itself goes in the `.tags` sidecar. Nothing on the device ever
// guesses a name: it is always computed from the identifier through
// subsoniccache_key().
//
// A directory of its own, like the other two services, so that two servers (or
// a server and Qobuz) can never hand the same file name to different songs.

#define SUBSONICCACHE_DIR ".local/subsonic-cache"

// The cache is transient: it empties itself and survives no power cycle. Half a
// gigabyte is plenty for a few albums and does not crowd a small card.
#define SUBSONICCACHE_MAX_BYTES (512L * 1024L * 1024L)

typedef unsigned long long subsonic_key_t;

// Where the card is. Once at startup and on every card change; NULL or empty
// disables the cache (and with it streamed playback).
void subsoniccache_set_root(const char *sd_root);
bool subsoniccache_ready(void);

// The stable key of a Subsonic identifier. Never returns 0, so that 0 can mean
// "no track".
subsonic_key_t subsoniccache_key(const char *song_id);

// The path this track would have, given the file suffix ("flac", "mp3"...).
// Says nothing about whether it exists.
void subsoniccache_path(subsonic_key_t key, const char *suffix, char *out, size_t size);

// True if the track has been downloaded in full.
bool subsoniccache_has(subsonic_key_t key, const char *suffix, char *out, size_t size);

// Like subsoniccache_has, but without knowing the format: tries every suffix
// this cache may have used.
bool subsoniccache_find(subsonic_key_t key, char *out, size_t size);

// Download progress for a bar, called from the download thread.
typedef void (*subsoniccache_progress_cb)(long done, long total, void *user);

// Starts downloading `url` into the cache and puts the local path in `out`.
// Returns once there is enough material for the decoder to open the file; the
// rest keeps arriving on its own thread. Blocks for the prebuffer, so call it
// from a worker thread.
//
// `duration_secs` is the track duration according to the API, 0 when unknown.
bool subsoniccache_start(subsonic_key_t key, const char *suffix, const char *url, int duration_secs, char *out,
						 size_t size);

// Waits until no download is in progress.
void subsoniccache_wait_idle(void);

// Called when the prebuffer will take more than a moment, with the estimate in
// seconds. Called from the download thread: bounce to the GUI thread yourself.
void subsoniccache_set_slow_start_cb(void (*cb)(int seconds));

// Abandons downloads in progress. Call when switching to another track.
void subsoniccache_abandon_all(void);

// The key of the track downloading right now, 0 if none.
subsonic_key_t subsoniccache_downloading_key(void);

// "Subsonic needs the network", even when nothing is downloading at this
// instant. Needed by the Wi-Fi parking logic; see qobuzcache_set_network_wanted.
void subsoniccache_set_network_wanted(bool wanted);
bool subsoniccache_network_wanted(void);

// True if `path` is inside the Subsonic cache.
bool subsoniccache_owns(const char *path);

// The cache directory, or NULL with no card.
const char *subsoniccache_dir(void);

// Writes beside the track what the API knows and the file does not: title,
// artist, album and whether the account has it starred (in `<file>.tags`) and
// the cover (in `<stem>.jpg`).
void subsoniccache_write_sidecars(subsonic_key_t key, const char *suffix, const char *title, const char *artist,
								  const char *album, const char *album_id, int track_number, const char *cover_url,
								  const char *song_id, bool starred);

// One field of the sidecar, by name. False when the path is not from this
// cache or the field is not there.
bool subsoniccache_tag(const char *path, const char *key, char *out, size_t size);

// Whether the account has the track starred, read back from the sidecar. The
// star on the player is drawn from this rather than asked of the server.
bool subsoniccache_is_starred(const char *path);

// Records a new answer for it, so the star stays right after a toggle without
// the server being asked again.
void subsoniccache_set_starred(const char *path, bool starred);

// The key read back from a cache path, 0 if the path is not from this cache.
subsonic_key_t subsoniccache_key_from_path(const char *path);

// The Subsonic album id the track belongs to, read back from the sidecar.
bool subsoniccache_album_id(const char *path, char *out, size_t size);

// The Subsonic song id, read back from the sidecar. Needed to report a play
// to the server when the cached file is what is playing.
bool subsoniccache_song_id(const char *path, char *out, size_t size);

// Why the last subsoniccache_start() failed, per thread.
const char *subsoniccache_last_error(void);

// How many tracks between automatic sweeps.
#define SUBSONICCACHE_CLEAR_EVERY 10

// Call for every track that enters the cache, with its path.
void subsoniccache_note_played(const char *path);

// How many paths the queue may protect from the automatic sweep.
#define SUBSONICCACHE_PROTECTED_MAX 64
void subsoniccache_set_protected(const char *const *paths, int count);

// Call on the way out: the cache does not survive a power cycle.
void subsoniccache_clear_on_exit(void);

long subsoniccache_bytes(void);
void subsoniccache_clear(void);

#endif /* SUBSONICCACHE_H */
