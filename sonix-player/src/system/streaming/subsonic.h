#ifndef SUBSONIC_H
#define SUBSONIC_H

#include <stdbool.h>
#include <stddef.h>

// Subsonic-compatible servers: Navidrome, Airsonic, Gonic, Ampache's gateway,
// and anything else that speaks the Subsonic API. Everything here is the plain
// API, so the same client works against all of them.
//
// Authentication is the token form of the protocol, not the password form:
//
//     u=<user>&s=<salt>&t=MD5(password + salt)
//
// The salt is random and generated once when the account is set up. The token
// is as good as the password for this server, so it is worth no more than it on
// disk -- but the password itself is never stored: a stolen R1 gives away
// access to the account and not the password, which is the same one people
// reuse elsewhere. When the password changes on the server the token stops
// working and the login page asks for it again.
//
// Every function that talks to the network blocks. Call them from a worker
// thread, never from the GUI thread -- the same rule as http.h and qobuz.h.

// Where the account lives and what was last said to it.
#define SUBSONIC_SERVER_MAX 256
#define SUBSONIC_USER_MAX 128
#define SUBSONIC_ID_MAX 64
#define SUBSONIC_TEXT_MAX 200
#define SUBSONIC_NAME_MAX 128
#define SUBSONIC_URL_MAX 1024
#define SUBSONIC_LONG_TEXT_MAX 4096

// What the lists show. Ids are opaque strings in Subsonic (Navidrome uses
// hashes), so they are kept as text everywhere.
typedef struct {
	char id[SUBSONIC_ID_MAX];
	char title[SUBSONIC_TEXT_MAX];
	char artist[SUBSONIC_NAME_MAX];
	char album[SUBSONIC_TEXT_MAX];
	char album_id[SUBSONIC_ID_MAX];
	char cover_id[SUBSONIC_ID_MAX];
	int duration; // seconds
	int track;
	int disc;
	int year;
	int bitrate; // kbps, 0 when the server did not say
	long long size;
	char suffix[8]; // flac, mp3, ... as reported by the server
	// Whether the account has this track starred. The server says so on the
	// track itself -- the date it was starred, and nothing when it was not --
	// so this costs no request of its own.
	bool starred;
} subsonic_song_t;

typedef struct {
	char id[SUBSONIC_ID_MAX];
	char title[SUBSONIC_TEXT_MAX];
	char artist[SUBSONIC_NAME_MAX];
	char artist_id[SUBSONIC_ID_MAX];
	char cover_id[SUBSONIC_ID_MAX];
	int year;
	int song_count;
	int duration;
	// Whether the account has it starred, as on a track.
	bool starred;
} subsonic_album_t;

typedef struct {
	char id[SUBSONIC_ID_MAX];
	char name[SUBSONIC_TEXT_MAX];
	char cover_id[SUBSONIC_ID_MAX];
	int album_count;
	bool starred; // whether the account has it starred
} subsonic_artist_t;

typedef struct {
	char name[SUBSONIC_TEXT_MAX];
	int song_count;
	int album_count;
} subsonic_genre_t;

// One year the library released records in. The API has no way to ask for the
// years themselves -- only for the albums of a given one -- so the list is
// gathered out of the albums, see subsonic_get_years().
typedef struct {
	int year;
	int album_count;
} subsonic_year_t;

typedef struct {
	char id[SUBSONIC_ID_MAX];
	char name[SUBSONIC_TEXT_MAX];
	char comment[SUBSONIC_TEXT_MAX];
	char cover_id[SUBSONIC_ID_MAX];
	int song_count;
	int duration;
} subsonic_playlist_t;

// ---------------------------------------------------------------------------
// Session
// ---------------------------------------------------------------------------

// Reads the saved server, user, salt and token. Once at startup, after
// config_init().
void subsonic_init(void);

// A server address has been saved.
bool subsonic_configured(void);

// A server address and a token are both present. Says nothing about whether
// the token still works -- only a request can answer that.
bool subsonic_logged_in(void);

const char *subsonic_server(void);
const char *subsonic_user(void);

// Why the last call failed, already fit to display. Empty on success. Per
// thread, like http_last_error().
const char *subsonic_last_error(void);

// Normalises what the user typed into the address the requests are built from:
// trims spaces, adds https:// when no scheme was given, and drops a trailing
// slash or "/rest". Exposed for the login page's own preview and tests.
void subsonic_normalise_url(const char *in, char *out, size_t size);

// Checks the credentials against ping.view without saving anything. Useful
// for the "Test connection" button. Blocks.
bool subsonic_test(const char *url, const char *user, const char *password);

// Checks the stored token against ping.view. Blocks.
bool subsonic_verify(void);

// Signs in, and on success saves the address, user, salt and token. The
// password itself is only used to compute the token and is never written.
// Blocks.
bool subsonic_login(const char *url, const char *user, const char *password);

// Forgets the token and salt, keeping the address and user so the login page
// opens with them filled in.
void subsonic_logout(void);

// ---------------------------------------------------------------------------
// Browsing. All return how many items they wrote, or -1 on error
// (subsonic_last_error() says what happened). All block.
//
// The API's own paging is used where it exists; getArtists has none, so the
// whole index is read and the requested slice cut out of it.
// ---------------------------------------------------------------------------

int subsonic_get_artists(int offset, subsonic_artist_t *out, int max);
int subsonic_get_artist_albums(const char *artist_id, int offset, subsonic_album_t *out, int max);

// The album and its songs in one request. `album_out` may be NULL when only
// the songs are wanted.
int subsonic_get_album(const char *album_id, subsonic_album_t *album_out, subsonic_song_t *out, int offset, int max);

// The server's own ordering: newest first is what the "Recently added" row
// shows.
int subsonic_get_newest_albums(int offset, subsonic_album_t *out, int max);

int subsonic_get_playlists(subsonic_playlist_t *out, int max);
int subsonic_get_playlist_songs(const char *playlist_id, subsonic_song_t *out, int offset, int max);

int subsonic_get_random_songs(subsonic_song_t *out, int max);

// The server's album list, alphabetical by name.
int subsonic_get_albums(int offset, subsonic_album_t *out, int max);

// Every song in the library, in whatever order the server keeps them.
//
// Subsonic has no "list all songs" call. The agreed way to ask for everything
// is a search with an empty query, which Navidrome answers with the whole
// library paginated (its own docs say so). The order is the server's own and
// cannot be chosen here.
int subsonic_get_all_songs(int offset, subsonic_song_t *out, int max);

// The artists who release records of their own, as opposed to every name that
// appears in a tag.
//
// getArtists answers with all of them -- composers and guest performers
// included -- so the list is narrowed here. Navidrome labels each one with an
// OpenSubsonic `roles` array, and "albumartist" is the role wanted. A server
// that sends no roles gets the other answer it does give: an artist with
// albums of its own is an album artist.
int subsonic_get_album_artists(int offset, subsonic_artist_t *out, int max);

// The years the library released records in, newest first, with how many
// records each. Built out of the albums -- there is no endpoint for this --
// and kept for the rest of the session, because a big library takes several
// requests to walk.
int subsonic_get_years(subsonic_year_t *out, int max);

// The orderings the server can put its album list in. Subsonic has no way to
// ask for "these albums, only the other way round": each of these is its own
// request and its own order, and the server says which it has.
typedef enum {
	SUBSONIC_ALBUMS_NAME,	 // alphabeticalByName
	SUBSONIC_ALBUMS_NEWEST,	 // newest
	SUBSONIC_ALBUMS_FREQUENT, // frequent: most played, the server's own count
	SUBSONIC_ALBUMS_RANDOM,	 // random
} subsonic_album_order_t;

int subsonic_get_albums_ordered(subsonic_album_order_t order, int offset, subsonic_album_t *out, int max);

// The albums of one year, and the ones played the most ("frequent", the
// server's own count of plays rather than the device's).
int subsonic_get_albums_by_year(int year, int offset, subsonic_album_t *out, int max);
int subsonic_get_frequent_albums(int offset, subsonic_album_t *out, int max);

// The account's favourites ("starred" in the protocol). The API has no paging
// for these, so the whole list is read and sliced, as with getArtists.
int subsonic_get_starred_songs(int offset, subsonic_song_t *out, int max);
int subsonic_get_starred_albums(int offset, subsonic_album_t *out, int max);
int subsonic_get_starred_artists(int offset, subsonic_artist_t *out, int max);

// Genres the server knows about, and the songs in one of them.
int subsonic_get_genres(subsonic_genre_t *out, int max);
int subsonic_get_songs_by_genre(const char *genre, int offset, subsonic_song_t *out, int max);

// A short biography for an artist, as the server has it. Empty when the server
// has none. Blocks.
bool subsonic_get_artist_info(const char *artist_id, char *out, size_t size);

// The lyrics of a track, looked up by artist and title (the classic API takes
// no song id). Empty when the server has none. Blocks.
bool subsonic_get_lyrics(const char *artist, const char *title, char *out, size_t size);

// Playlist editing. All block. `new_id` receives the identifier of the
// playlist just made, and may be NULL.
bool subsonic_create_playlist(const char *name, char *new_id, size_t size);
bool subsonic_delete_playlist(const char *playlist_id);
bool subsonic_playlist_add_song(const char *playlist_id, const char *song_id);
bool subsonic_playlist_remove_song(const char *playlist_id, int index);

int subsonic_search_songs(const char *query, int offset, subsonic_song_t *out, int max);
int subsonic_search_albums(const char *query, int offset, subsonic_album_t *out, int max);
int subsonic_search_artists(const char *query, int offset, subsonic_artist_t *out, int max);

// Marks an item as a favourite, or takes the mark away. Idempotent: marking an
// item that is already marked is not an error. Blocks.
typedef enum {
	SUBSONIC_STAR_SONG = 0,
	SUBSONIC_STAR_ALBUM,
	SUBSONIC_STAR_ARTIST,
} subsonic_star_kind_t;

bool subsonic_set_star(subsonic_star_kind_t kind, const char *id, bool starred);

// Reports a play to the server ("scrobbling"). `submission` false announces
// that the track has started, true that it has been played. Blocks.
bool subsonic_scrobble(const char *song_id, bool submission);

// Whether plays are reported to the server. On by default.
bool subsonic_scrobble_enabled(void);
void subsonic_set_scrobble_enabled(bool on);

// ---------------------------------------------------------------------------
// Addresses for the player and for images
// ---------------------------------------------------------------------------

// The URL of a song's audio, for streaming. `format=raw` asks the server for
// the file as it is: no transcoding, so a FLAC stays a FLAC. The URL carries
// the token, because stream.view needs the same authentication as everything
// else.
bool subsonic_stream_url(const subsonic_song_t *song, char *out, size_t size);

// The URL of the original file, for keeping on the card.
bool subsonic_download_url(const subsonic_song_t *song, char *out, size_t size);

// The URL of an item's cover art. `pixels` is the requested square in pixels,
// or 0 for the server's default.
bool subsonic_cover_url(const char *cover_id, int pixels, char *out, size_t size);

#endif /* SUBSONIC_H */
