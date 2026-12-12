#include "subsonic.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "src/system/core/config.h"
#include "src/system/core/json.h"
#include "src/system/core/lang.h"
#include "src/system/core/md5.h"
#include "src/system/net/http.h"

// A reply with a few thousand songs in it runs to a couple of megabytes. The
// cap keeps a runaway answer from becoming a memory problem on a device with
// 64 MB in total, as qobuz.c does for its own catalogue.
#define SUBSONIC_TIMEOUT_SECS 20
#define SUBSONIC_BODY_LIMIT (4 * 1024 * 1024)

// What the server is told about the client. The protocol requires a name and a
// version string.
#define SUBSONIC_CLIENT "SonixArgo"
#define SUBSONIC_API_VERSION "1.16.1"

static char base_url[SUBSONIC_SERVER_MAX];
static char username[SUBSONIC_USER_MAX];
static char salt[33];
static char token[MD5_HEX_LEN];

// Per-thread like http_last_error(): more than one worker can have a request
// in flight, and they must not overwrite each other's result.
static __thread char last_error[256];

const char *subsonic_last_error(void) { return last_error; }

static void set_error(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void set_error(const char *fmt, ...) {
	va_list args;
	va_start(args, fmt);
	vsnprintf(last_error, sizeof(last_error), fmt, args);
	va_end(args);
}

static void clear_error(void) { last_error[0] = '\0'; }

// The gathered list of years, defined with the rest of the listings that have
// no endpoint of their own. Forgotten whenever the account behind the session
// changes.
static void years_forget(void);

// Scrobbling can be turned off without signing out: some servers are shared,
// and a listener may not want every play written into their history.
static bool scrobble_on = true;

// ---------------------------------------------------------------------------
// session
// ---------------------------------------------------------------------------

void subsonic_init(void) {
	snprintf(base_url, sizeof(base_url), "%s", config_get("subsonic", "url", ""));
	snprintf(username, sizeof(username), "%s", config_get("subsonic", "user", ""));
	snprintf(salt, sizeof(salt), "%s", config_get("subsonic", "salt", ""));
	snprintf(token, sizeof(token), "%s", config_get("subsonic", "token", ""));
	scrobble_on = config_get_bool("subsonic", "scrobble", true);

	// A token without its salt cannot be recomputed or sent, and a stale one
	// only produces a confusing 40 from every request. Both go together.
	if (!salt[0] || !token[0]) {
		salt[0] = '\0';
		token[0] = '\0';
	}
	years_forget();

	printf("subsonic: %s, %s\n", subsonic_configured() ? "server saved" : "no server",
		   subsonic_logged_in() ? "saved session" : "no session");
}

bool subsonic_configured(void) { return base_url[0] != '\0'; }
bool subsonic_logged_in(void) { return base_url[0] && username[0] && salt[0] && token[0]; }
const char *subsonic_server(void) { return base_url; }
const char *subsonic_user(void) { return username; }

static bool compute_token(const char *password, const char *salt_in, char out[MD5_HEX_LEN]) {
	size_t length = strlen(password) + strlen(salt_in);
	char *joined = malloc(length + 1);
	if (!joined) {
		set_error("%s", tr("Not enough memory to sign in."));
		return false;
	}
	snprintf(joined, length + 1, "%s%s", password, salt_in);
	md5_hex(joined, length, out);
	free(joined);
	return true;
}

// 16 random bytes as hex. /dev/urandom when it is there -- it is the one source
// on this device that cannot be predicted -- and a clock-seeded generator only
// as a fallback. The salt does not have to be secret, but it does have to be
// different for each account: reusing one lets a token from another server be
// replayed here.
static void random_salt(char out[33]) {
	unsigned char raw[16];
	size_t got = 0;

	FILE *f = fopen("/dev/urandom", "rb");
	if (f) {
		got = fread(raw, 1, sizeof(raw), f);
		fclose(f);
	}
	if (got != sizeof(raw)) {
		unsigned seed = (unsigned)time(NULL) ^ (unsigned)clock();
		for (size_t i = 0; i < sizeof(raw); i++) {
			seed = seed * 1103515245u + 12345u;
			raw[i] = (unsigned char)(seed >> 16);
		}
	}

	static const char HEX[] = "0123456789abcdef";
	for (int i = 0; i < 16; i++) {
		out[i * 2] = HEX[raw[i] >> 4];
		out[i * 2 + 1] = HEX[raw[i] & 0x0F];
	}
	out[32] = '\0';
}

void subsonic_normalise_url(const char *in, char *out, size_t size) {
	if (!out || size == 0) {
		return;
	}
	out[0] = '\0';
	if (!in) {
		return;
	}

	char work[SUBSONIC_SERVER_MAX];
	snprintf(work, sizeof(work), "%s", in);

	char *start = work;
	while (*start == ' ' || *start == '\t' || *start == '\r' || *start == '\n') {
		start++;
	}
	char *end = start + strlen(start);
	while (end > start && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) {
		*--end = '\0';
	}
	if (!*start) {
		return;
	}

	// A trailing slash and a trailing "/rest" are both common when someone
	// copies an address out of a browser or a README; requests are built as
	// "<base>/rest/<endpoint>", so neither may stay. The slash is removed
	// first so ".../rest/" is recognised as ".../rest".
	size_t length = strlen(start);
	while (length > 8 && start[length - 1] == '/') {
		start[--length] = '\0';
	}
	if (length > 5 && strcasecmp(start + length - 5, "/rest") == 0) {
		start[length - 5] = '\0';
		length -= 5;
	}
	while (length > 8 && start[length - 1] == '/') {
		start[--length] = '\0';
	}

	char full[SUBSONIC_SERVER_MAX + 16];
	if (strstr(start, "://")) {
		snprintf(full, sizeof(full), "%s", start);
	} else {
		// A host on its own, as people type it. https is the only sensible
		// default: a Navidrome behind a tunnel is https, and a plain server on
		// a LAN is usually reached as http:// on purpose.
		snprintf(full, sizeof(full), "https://%s", start);
	}
	snprintf(out, size, "%s", full);
}

bool subsonic_scrobble_enabled(void) { return scrobble_on; }

void subsonic_set_scrobble_enabled(bool on) {
	scrobble_on = on;
	config_set_bool("subsonic", "scrobble", on);
}

void subsonic_logout(void) {
	years_forget();

	salt[0] = '\0';
	token[0] = '\0';
	config_set("subsonic", "salt", "");
	config_set("subsonic", "token", "");
	config_save();
	printf("subsonic: session closed\n");
}

// ---------------------------------------------------------------------------
// making a request
// ---------------------------------------------------------------------------

static bool auth_query(const char *user, const char *salt_in, const char *token_in, char *out, size_t size) {
	char encoded[SUBSONIC_USER_MAX * 3 + 1];
	http_url_encode(user, encoded, sizeof(encoded));

	int n = snprintf(out, size, "u=%s&s=%s&t=%s&v=%s&c=%s&f=json", encoded, salt_in, token_in, SUBSONIC_API_VERSION,
					 SUBSONIC_CLIENT);
	return n > 0 && (size_t)n < size;
}

static bool build_url(const char *server, const char *user, const char *salt_in, const char *token_in,
					  const char *endpoint, const char *params, char *out, size_t size) {
	char auth[768];
	if (!auth_query(user, salt_in, token_in, auth, sizeof(auth))) {
		set_error("%s", tr("The saved sign-in is too long to use."));
		return false;
	}

	int n = snprintf(out, size, "%s/rest/%s?%s", server, endpoint, auth);
	if (n < 0 || (size_t)n >= size) {
		set_error("%s", tr("The address is too long."));
		return false;
	}
	if (params && params[0]) {
		n += snprintf(out + n, size - (size_t)n, "&%s", params);
		if ((size_t)n >= size) {
			set_error("%s", tr("The address is too long."));
			return false;
		}
	}
	return true;
}

static const char *code_text(long code) {
	switch (code) {
	case 10:
		return tr("The server needs a parameter the player did not send.");
	case 20:
		return tr("This server does not support the version of the player.");
	case 30:
		return tr("This player does not support the version of the server.");
	case 40:
		return tr("Wrong username or password.");
	case 41:
		return tr("This server does not support token authentication.");
	case 42:
		return tr("This server does not accept the authentication used.");
	case 43:
		return tr("The saved sign-in is no longer valid. Sign in again.");
	case 44:
		return tr("The server rejected the salt of the request.");
	case 50:
		return tr("This user is not allowed to do that.");
	case 60:
		return tr("The trial period of the server has expired.");
	case 70:
		return tr("The server could not find what was asked for.");
	case 80:
		return tr("The server has no media to send.");
	default:
		return NULL;
	}
}

// Everything is inside "subsonic-response": {"subsonic-response":{"status":…}}.
// The document's root is that outer object, so every read starts one level in.
static int response(const json_doc_t *doc) {
	int root = json_root(doc);
	int inner = json_get(doc, root, "subsonic-response");
	return inner >= 0 ? inner : root;
}

// Subsonic reports errors as a 200 with
// {"subsonic-response":{"status":"failed","error":{"code":40,"message":"..."}}},
// but proxies in front of the server (a Cloudflare tunnel, for one) can answer
// with an HTTP error and no JSON at all. Both are handled here.
static bool note_api_error(const json_doc_t *doc, int status) {
	int error = json_get(doc, response(doc), "error");

	char message[256] = "";
	long code = 0;
	if (error >= 0) {
		json_obj_str(doc, error, "message", message, sizeof(message));
		code = json_obj_long(doc, error, "code", 0);
	}

	// The server's own message is written for a human and beats anything
	// invented here.
	if (message[0]) {
		set_error("%s", message);
		return true;
	}
	const char *text = code_text(code);
	if (text) {
		set_error("%s", text);
		return true;
	}
	set_error(tr("The server answered with HTTP %d."), status);
	return true;
}

static bool response_failed(const json_doc_t *doc) {
	char state[16] = "";
	json_obj_str(doc, response(doc), "status", state, sizeof(state));
	return strcmp(state, "failed") == 0;
}

static bool request(const char *url, char **body, json_doc_t *doc) {
	int status = 0;
	size_t length = 0;
	if (!http_get_ex(url, NULL, true, body, &length, SUBSONIC_BODY_LIMIT, SUBSONIC_TIMEOUT_SECS, &status)) {
		const char *why = http_last_error();
		set_error("%s", why && why[0] ? why : tr("The server did not answer."));
		return false;
	}

	if (!json_parse(*body, doc)) {
		free(*body);
		*body = NULL;
		if (status >= 400) {
			set_error(tr("The server answered with HTTP %d."), status);
		} else {
			set_error("%s", tr("The server's reply could not be read."));
		}
		return false;
	}

	if (response_failed(doc) || status >= 400) {
		note_api_error(doc, status);
		json_free(doc);
		free(*body);
		*body = NULL;
		return false;
	}

	return true;
}

static bool api_call(const char *endpoint, const char *params, char **body, json_doc_t *doc) {
	clear_error();

	if (!subsonic_logged_in()) {
		set_error("%s", tr("Sign in to your Subsonic server first."));
		return false;
	}

	char url[SUBSONIC_URL_MAX];
	if (!build_url(base_url, username, salt, token, endpoint, params, url, sizeof(url))) {
		return false;
	}
	return request(url, body, doc);
}

static void api_done(char *body, json_doc_t *doc) {
	json_free(doc);
	free(body);
}

static bool ping_with(const char *server, const char *user, const char *salt_in, const char *token_in) {
	clear_error();

	char url[SUBSONIC_URL_MAX];
	if (!build_url(server, user, salt_in, token_in, "ping.view", NULL, url, sizeof(url))) {
		return false;
	}

	char *body = NULL;
	json_doc_t doc;
	if (!request(url, &body, &doc)) {
		return false;
	}
	api_done(body, &doc);
	return true;
}

bool subsonic_test(const char *url, const char *user, const char *password) {
	clear_error();

	if (!url || !*url || !user || !*user || !password || !*password) {
		set_error("%s", tr("A server, a user and a password are required."));
		return false;
	}

	char server[SUBSONIC_SERVER_MAX];
	subsonic_normalise_url(url, server, sizeof(server));
	if (!server[0]) {
		set_error("%s", tr("The server address is not valid."));
		return false;
	}

	char probe_salt[33];
	random_salt(probe_salt);
	char probe_token[MD5_HEX_LEN];
	if (!compute_token(password, probe_salt, probe_token)) {
		return false;
	}
	return ping_with(server, user, probe_salt, probe_token);
}

bool subsonic_verify(void) {
	if (!subsonic_logged_in()) {
		set_error("%s", tr("Sign in to your Subsonic server first."));
		return false;
	}
	return ping_with(base_url, username, salt, token);
}

bool subsonic_login(const char *url, const char *user, const char *password) {
	clear_error();

	if (!url || !*url || !user || !*user || !password || !*password) {
		set_error("%s", tr("A server, a user and a password are required."));
		return false;
	}

	char server[SUBSONIC_SERVER_MAX];
	subsonic_normalise_url(url, server, sizeof(server));
	if (!server[0]) {
		set_error("%s", tr("The server address is not valid."));
		return false;
	}

	char new_salt[33];
	random_salt(new_salt);
	char new_token[MD5_HEX_LEN];
	if (!compute_token(password, new_salt, new_token)) {
		return false;
	}

	// Checked before anything is saved: a typo must not replace a working
	// session with a broken one.
	if (!ping_with(server, user, new_salt, new_token)) {
		return false;
	}

	snprintf(base_url, sizeof(base_url), "%s", server);
	snprintf(username, sizeof(username), "%s", user);
	snprintf(salt, sizeof(salt), "%s", new_salt);
	snprintf(token, sizeof(token), "%s", new_token);

	config_set("subsonic", "url", base_url);
	config_set("subsonic", "user", username);
	config_set("subsonic", "salt", salt);
	config_set("subsonic", "token", token);
	config_save();

	printf("subsonic: signed in as %s at %s\n", username, base_url);
	return true;
}

// ---------------------------------------------------------------------------
// from JSON into the structs
// ---------------------------------------------------------------------------

// A song inside an album does not repeat the album's own fields; the album is
// read once and handed to every song, as qobuz.c does.
// The date the account starred something, which is the server's way of saying
// that it did. Absent on everything it has not.
static bool read_starred(const json_doc_t *doc, int obj) {
	char value[32] = "";
	return json_obj_str(doc, obj, "starred", value, sizeof(value)) && value[0];
}

static void read_song(const json_doc_t *doc, int obj, const subsonic_album_t *album_hint, subsonic_song_t *s) {
	memset(s, 0, sizeof(*s));
	if (obj < 0) {
		return;
	}

	json_obj_str(doc, obj, "id", s->id, sizeof(s->id));
	if (!json_obj_str(doc, obj, "title", s->title, sizeof(s->title)) || !s->title[0]) {
		json_obj_str(doc, obj, "name", s->title, sizeof(s->title));
	}
	if (!json_obj_str(doc, obj, "artist", s->artist, sizeof(s->artist)) || !s->artist[0]) {
		if (!json_obj_str(doc, obj, "displayArtist", s->artist, sizeof(s->artist)) || !s->artist[0]) {
			if (album_hint) {
				snprintf(s->artist, sizeof(s->artist), "%s", album_hint->artist);
			}
		}
	}
	if (!json_obj_str(doc, obj, "album", s->album, sizeof(s->album)) || !s->album[0]) {
		if (album_hint) {
			snprintf(s->album, sizeof(s->album), "%s", album_hint->title);
		}
	}
	if (!json_obj_str(doc, obj, "albumId", s->album_id, sizeof(s->album_id)) || !s->album_id[0]) {
		if (!json_obj_str(doc, obj, "parent", s->album_id, sizeof(s->album_id)) || !s->album_id[0]) {
			if (album_hint) {
				snprintf(s->album_id, sizeof(s->album_id), "%s", album_hint->id);
			}
		}
	}
	if (!json_obj_str(doc, obj, "coverArt", s->cover_id, sizeof(s->cover_id)) || !s->cover_id[0]) {
		if (album_hint) {
			snprintf(s->cover_id, sizeof(s->cover_id), "%s", album_hint->cover_id);
		}
	}

	s->duration = (int)json_obj_long(doc, obj, "duration", 0);
	s->track = (int)json_obj_long(doc, obj, "track", 0);
	s->disc = (int)json_obj_long(doc, obj, "discNumber", 0);
	s->year = (int)json_obj_long(doc, obj, "year", 0);
	s->bitrate = (int)json_obj_long(doc, obj, "bitRate", 0);
	s->size = json_obj_llong(doc, obj, "size", 0);
	json_obj_str(doc, obj, "suffix", s->suffix, sizeof(s->suffix));

	s->starred = read_starred(doc, obj);
}

static void read_album(const json_doc_t *doc, int obj, subsonic_album_t *a) {
	memset(a, 0, sizeof(*a));
	if (obj < 0) {
		return;
	}

	json_obj_str(doc, obj, "id", a->id, sizeof(a->id));
	if (!json_obj_str(doc, obj, "name", a->title, sizeof(a->title)) || !a->title[0]) {
		json_obj_str(doc, obj, "title", a->title, sizeof(a->title));
	}
	if (!json_obj_str(doc, obj, "artist", a->artist, sizeof(a->artist)) || !a->artist[0]) {
		if (!json_obj_str(doc, obj, "displayArtist", a->artist, sizeof(a->artist)) || !a->artist[0]) {
			json_obj_str(doc, obj, "albumArtist", a->artist, sizeof(a->artist));
		}
	}
	if (!json_obj_str(doc, obj, "artistId", a->artist_id, sizeof(a->artist_id)) || !a->artist_id[0]) {
		json_obj_str(doc, obj, "displayArtistId", a->artist_id, sizeof(a->artist_id));
	}
	json_obj_str(doc, obj, "coverArt", a->cover_id, sizeof(a->cover_id));

	a->year = (int)json_obj_long(doc, obj, "year", 0);
	a->song_count = (int)json_obj_long(doc, obj, "songCount", 0);
	a->duration = (int)json_obj_long(doc, obj, "duration", 0);
	a->starred = read_starred(doc, obj);
}

static void read_artist(const json_doc_t *doc, int obj, subsonic_artist_t *a) {
	memset(a, 0, sizeof(*a));
	if (obj < 0) {
		return;
	}

	json_obj_str(doc, obj, "id", a->id, sizeof(a->id));
	json_obj_str(doc, obj, "name", a->name, sizeof(a->name));
	if (!json_obj_str(doc, obj, "coverArt", a->cover_id, sizeof(a->cover_id)) || !a->cover_id[0]) {
		json_obj_str(doc, obj, "artistImageUrl", a->cover_id, sizeof(a->cover_id));
	}
	a->album_count = (int)json_obj_long(doc, obj, "albumCount", 0);
	a->starred = read_starred(doc, obj);
}

static void read_playlist(const json_doc_t *doc, int obj, subsonic_playlist_t *p) {
	memset(p, 0, sizeof(*p));
	if (obj < 0) {
		return;
	}

	json_obj_str(doc, obj, "id", p->id, sizeof(p->id));
	json_obj_str(doc, obj, "name", p->name, sizeof(p->name));
	json_obj_str(doc, obj, "comment", p->comment, sizeof(p->comment));
	json_obj_str(doc, obj, "coverArt", p->cover_id, sizeof(p->cover_id));
	p->song_count = (int)json_obj_long(doc, obj, "songCount", 0);
	p->duration = (int)json_obj_long(doc, obj, "duration", 0);
}

typedef void (*reader_fn)(const json_doc_t *doc, int obj, void *out, int index);

static void song_reader(const json_doc_t *doc, int obj, void *out, int index) {
	read_song(doc, obj, NULL, &((subsonic_song_t *)out)[index]);
}
static void album_reader(const json_doc_t *doc, int obj, void *out, int index) {
	read_album(doc, obj, &((subsonic_album_t *)out)[index]);
}
static void playlist_reader(const json_doc_t *doc, int obj, void *out, int index) {
	read_playlist(doc, obj, &((subsonic_playlist_t *)out)[index]);
}
static void artist_reader(const json_doc_t *doc, int obj, void *out, int index) {
	read_artist(doc, obj, &((subsonic_artist_t *)out)[index]);
}
static void genre_reader(const json_doc_t *doc, int obj, void *out, int index) {
	subsonic_genre_t *g = &((subsonic_genre_t *)out)[index];
	memset(g, 0, sizeof(*g));
	if (obj < 0) {
		return;
	}
	if (!json_obj_str(doc, obj, "value", g->name, sizeof(g->name)) || !g->name[0]) {
		json_obj_str(doc, obj, "name", g->name, sizeof(g->name));
	}
	g->song_count = (int)json_obj_long(doc, obj, "songCount", 0);
	g->album_count = (int)json_obj_long(doc, obj, "albumCount", 0);
}

// Reads up to `max` entries of `array`, skipping the first `offset`. Used for
// the endpoints that have no paging of their own, so the slice the GUI asks
// for is cut here.
static int read_slice(const json_doc_t *doc, int array, reader_fn read, void *out, int max, int offset) {
	if (array < 0 || max <= 0) {
		return 0;
	}
	int total = json_len(doc, array);
	if (offset < 0) {
		offset = 0;
	}
	int count = 0;
	for (int i = offset; i < total && count < max; i++) {
		read(doc, json_at(doc, array, i), out, count);
		count++;
	}
	return count;
}

// ---------------------------------------------------------------------------
// browsing
// ---------------------------------------------------------------------------

int subsonic_get_artists(int offset, subsonic_artist_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getArtists.view", NULL, &body, &doc)) {
		return -1;
	}

	// getArtists answers with an index of letters, each holding its artists.
	// There is no paging: the whole index is flattened here and the requested
	// slice cut out, so a caller that walks the list page by page sees the
	// same behaviour as with the endpoints that do paginate.
	int indexes = json_path(&doc, response(&doc), "artists.index");
	int index_count = json_len(&doc, indexes);

	int seen = 0;
	int count = 0;
	for (int i = 0; i < index_count && count < max; i++) {
		int artists = json_get(&doc, json_at(&doc, indexes, i), "artist");
		int artist_count = json_len(&doc, artists);
		for (int k = 0; k < artist_count && count < max; k++) {
			if (seen++ < offset) {
				continue;
			}
			read_artist(&doc, json_at(&doc, artists, k), &out[count++]);
		}
	}

	api_done(body, &doc);
	return count;
}

int subsonic_get_artist_albums(const char *artist_id, int offset, subsonic_album_t *out, int max) {
	if (!artist_id || !*artist_id || max <= 0) {
		return 0;
	}

	char encoded[SUBSONIC_ID_MAX * 3 + 1];
	http_url_encode(artist_id, encoded, sizeof(encoded));

	char params[SUBSONIC_ID_MAX * 3 + 16];
	snprintf(params, sizeof(params), "id=%s", encoded);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getArtist.view", params, &body, &doc)) {
		return -1;
	}

	int albums = json_path(&doc, response(&doc), "artist.album");
	int count = read_slice(&doc, albums, album_reader, out, max, offset);

	api_done(body, &doc);
	return count;
}

int subsonic_get_album(const char *album_id, subsonic_album_t *album_out, subsonic_song_t *out, int offset, int max) {
	if (!album_id || !*album_id || max <= 0) {
		return 0;
	}

	char encoded[SUBSONIC_ID_MAX * 3 + 1];
	http_url_encode(album_id, encoded, sizeof(encoded));

	char params[SUBSONIC_ID_MAX * 3 + 16];
	snprintf(params, sizeof(params), "id=%s", encoded);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getAlbum.view", params, &body, &doc)) {
		return -1;
	}

	int album = json_get(&doc, response(&doc), "album");

	// Even when the caller does not want the album back, it is read here: the
	// songs inside it carry no album title, artist or cover of their own; this
	// is what gives their rows something to show.
	subsonic_album_t local;
	subsonic_album_t *hint = album_out ? album_out : &local;
	read_album(&doc, album, hint);

	int songs = json_get(&doc, album, "song");
	int total = json_len(&doc, songs);
	int count = 0;
	for (int i = (offset < 0 ? 0 : offset); i < total && count < max; i++) {
		read_song(&doc, json_at(&doc, songs, i), hint, &out[count++]);
	}

	api_done(body, &doc);
	return count;
}

int subsonic_get_newest_albums(int offset, subsonic_album_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	char params[64];
	snprintf(params, sizeof(params), "type=newest&size=%d&offset=%d", max, offset < 0 ? 0 : offset);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getAlbumList2.view", params, &body, &doc)) {
		return -1;
	}

	int albums = json_path(&doc, response(&doc), "albumList2.album");
	int count = read_slice(&doc, albums, album_reader, out, max, 0);

	api_done(body, &doc);
	return count;
}

int subsonic_get_playlists(subsonic_playlist_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getPlaylists.view", NULL, &body, &doc)) {
		return -1;
	}

	int playlists = json_path(&doc, response(&doc), "playlists.playlist");
	int count = read_slice(&doc, playlists, playlist_reader, out, max, 0);

	api_done(body, &doc);
	return count;
}

int subsonic_get_playlist_songs(const char *playlist_id, subsonic_song_t *out, int offset, int max) {
	if (!playlist_id || !*playlist_id || max <= 0) {
		return 0;
	}

	char encoded[SUBSONIC_ID_MAX * 3 + 1];
	http_url_encode(playlist_id, encoded, sizeof(encoded));

	char params[SUBSONIC_ID_MAX * 3 + 16];
	snprintf(params, sizeof(params), "id=%s", encoded);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getPlaylist.view", params, &body, &doc)) {
		return -1;
	}

	int songs = json_path(&doc, response(&doc), "playlist.entry");
	int count = read_slice(&doc, songs, song_reader, out, max, offset);

	api_done(body, &doc);
	return count;
}

int subsonic_get_random_songs(subsonic_song_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	char params[32];
	snprintf(params, sizeof(params), "size=%d", max);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getRandomSongs.view", params, &body, &doc)) {
		return -1;
	}

	int songs = json_path(&doc, response(&doc), "randomSongs.song");
	int count = read_slice(&doc, songs, song_reader, out, max, 0);

	api_done(body, &doc);
	return count;
}

int subsonic_search_songs(const char *query, int offset, subsonic_song_t *out, int max) {
	if (!query || !*query || max <= 0) {
		return 0;
	}

	char encoded[512];
	http_url_encode(query, encoded, sizeof(encoded));

	char params[640];
	snprintf(params, sizeof(params), "query=%s&songCount=%d&songOffset=%d&artistCount=0&albumCount=0", encoded, max,
			 offset < 0 ? 0 : offset);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("search3.view", params, &body, &doc)) {
		return -1;
	}

	int songs = json_path(&doc, response(&doc), "searchResult3.song");
	int count = read_slice(&doc, songs, song_reader, out, max, 0);

	api_done(body, &doc);
	return count;
}

int subsonic_get_albums(int offset, subsonic_album_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	char params[96];
	snprintf(params, sizeof(params), "type=alphabeticalByName&size=%d&offset=%d", max, offset < 0 ? 0 : offset);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getAlbumList2.view", params, &body, &doc)) {
		return -1;
	}

	int albums = json_path(&doc, response(&doc), "albumList2.album");
	int count = read_slice(&doc, albums, album_reader, out, max, 0);

	api_done(body, &doc);
	return count;
}

// ---------------------------------------------------------------------------
// The listings the API has no direct call for
//
// "All songs", "album artists" and "years" are all things a music player shows
// and Subsonic has no endpoint for. Each is assembled out of a call it does
// have, in the way its own implementers say to do it.
// ---------------------------------------------------------------------------

int subsonic_get_all_songs(int offset, subsonic_song_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	// An empty query is the whole library: Navidrome's own API documentation
	// says so, and it is how the other clients build their Songs list. The two
	// other buckets are turned off so the server does not search for them and
	// send what nobody will use.
	char params[96];
	snprintf(params, sizeof(params), "query=&songCount=%d&songOffset=%d&artistCount=0&albumCount=0", max,
			 offset < 0 ? 0 : offset);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("search3.view", params, &body, &doc)) {
		return -1;
	}

	int songs = json_path(&doc, response(&doc), "searchResult3.song");
	int count = read_slice(&doc, songs, song_reader, out, max, 0);

	api_done(body, &doc);
	return count;
}

// Whether one artist from getArtists releases records of its own.
//
// Navidrome labels each name with an OpenSubsonic `roles` array, and
// "albumartist" is the role this needs. A server that says nothing about roles
// is answered with what it does give: a name with albums of its own is an
// album artist here.
static bool artist_is_album_artist(const json_doc_t *doc, int obj) {
	int roles = json_get(doc, obj, "roles");
	int count = json_len(doc, roles);
	bool named = false;
	for (int i = 0; i < count; i++) {
		char role[32];
		if (!json_str(doc, json_at(doc, roles, i), role, sizeof(role)) || !role[0]) {
			continue;
		}
		named = true;
		if (strcasecmp(role, "albumartist") == 0) {
			return true;
		}
	}

	// The server named the roles and none of them was album artist.
	if (named) {
		return false;
	}
	return json_obj_long(doc, obj, "albumCount", 0) > 0;
}

int subsonic_get_album_artists(int offset, subsonic_artist_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getArtists.view", NULL, &body, &doc)) {
		return -1;
	}

	// The same flattening as subsonic_get_artists(), with the names that
	// release nothing of their own left out before the slice is cut.
	int indexes = json_path(&doc, response(&doc), "artists.index");
	int index_count = json_len(&doc, indexes);

	int seen = 0;
	int count = 0;
	for (int i = 0; i < index_count && count < max; i++) {
		int artists = json_get(&doc, json_at(&doc, indexes, i), "artist");
		int artist_count = json_len(&doc, artists);
		for (int k = 0; k < artist_count && count < max; k++) {
			int obj = json_at(&doc, artists, k);
			if (!artist_is_album_artist(&doc, obj)) {
				continue;
			}
			if (seen++ < offset) {
				continue;
			}
			read_artist(&doc, obj, &out[count++]);
		}
	}

	api_done(body, &doc);
	return count;
}

// The years, gathered out of the albums and then kept for the rest of the
// session. Walking the albums is several requests on a library of any size,
// and the answer changes only when the library is rescanned.
#define SUBSONIC_YEAR_MAX 256
static subsonic_year_t years_held[SUBSONIC_YEAR_MAX];
static int years_held_count = -1; // -1: not gathered yet

static void years_forget(void) { years_held_count = -1; }

static void year_add(int year) {
	if (year <= 0) {
		return;
	}
	for (int i = 0; i < years_held_count; i++) {
		if (years_held[i].year == year) {
			years_held[i].album_count++;
			return;
		}
	}
	if (years_held_count >= SUBSONIC_YEAR_MAX) {
		return;
	}
	years_held[years_held_count].year = year;
	years_held[years_held_count].album_count = 1;
	years_held_count++;
}

static int year_newer_first(const void *a, const void *b) {
	const subsonic_year_t *x = a;
	const subsonic_year_t *y = b;
	return y->year - x->year;
}

static void years_gather(void) {
	years_held_count = 0;

	// One page at a time: the album list is paged, and a page is all the
	// memory a device with 64 MB should give this.
	static subsonic_album_t batch[128];
	int offset = 0;
	for (int page = 0; page < 40; page++) {
		int n = subsonic_get_albums(offset, batch, 128);
		if (n < 0) {
			break;
		}
		for (int i = 0; i < n; i++) {
			year_add(batch[i].year);
		}
		offset += n;
		if (n < 128) {
			break;
		}
	}

	qsort(years_held, (size_t)years_held_count, sizeof(years_held[0]), year_newer_first);
}

int subsonic_get_years(subsonic_year_t *out, int max) {
	if (max <= 0) {
		return 0;
	}
	if (years_held_count < 0) {
		years_gather();
	}
	int count = years_held_count < max ? years_held_count : max;
	memcpy(out, years_held, (size_t)count * sizeof(*out));
	return count;
}

// The album list under one of getAlbumList2's orderings. `year` is the one
// `type=byYear` asks for, and 0 for the orderings that take none.
static int album_list_of(const char *type, int year, int offset, subsonic_album_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	char params[128];
	if (year > 0) {
		snprintf(params, sizeof(params), "type=%s&fromYear=%d&toYear=%d&size=%d&offset=%d", type, year, year, max,
				 offset < 0 ? 0 : offset);
	} else {
		snprintf(params, sizeof(params), "type=%s&size=%d&offset=%d", type, max, offset < 0 ? 0 : offset);
	}

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getAlbumList2.view", params, &body, &doc)) {
		return -1;
	}

	int albums = json_path(&doc, response(&doc), "albumList2.album");
	int count = read_slice(&doc, albums, album_reader, out, max, 0);

	api_done(body, &doc);
	return count;
}

int subsonic_get_albums_ordered(subsonic_album_order_t order, int offset, subsonic_album_t *out, int max) {
	static const char *const TYPE[] = {"alphabeticalByName", "newest", "frequent", "random"};
	if (order < 0 || order >= (int)(sizeof(TYPE) / sizeof(TYPE[0]))) {
		order = SUBSONIC_ALBUMS_NAME;
	}
	return album_list_of(TYPE[order], 0, offset, out, max);
}

int subsonic_get_albums_by_year(int year, int offset, subsonic_album_t *out, int max) {
	if (year <= 0) {
		return 0;
	}
	return album_list_of("byYear", year, offset, out, max);
}

int subsonic_get_frequent_albums(int offset, subsonic_album_t *out, int max) {
	return album_list_of("frequent", 0, offset, out, max);
}

int subsonic_get_starred_songs(int offset, subsonic_song_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getStarred2.view", NULL, &body, &doc)) {
		return -1;
	}

	int songs = json_path(&doc, response(&doc), "starred2.song");
	int count = read_slice(&doc, songs, song_reader, out, max, offset);

	api_done(body, &doc);
	return count;
}

int subsonic_get_starred_albums(int offset, subsonic_album_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getStarred2.view", NULL, &body, &doc)) {
		return -1;
	}

	int albums = json_path(&doc, response(&doc), "starred2.album");
	int count = read_slice(&doc, albums, album_reader, out, max, offset);

	api_done(body, &doc);
	return count;
}

int subsonic_get_starred_artists(int offset, subsonic_artist_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getStarred2.view", NULL, &body, &doc)) {
		return -1;
	}

	int artists = json_path(&doc, response(&doc), "starred2.artist");
	int count = read_slice(&doc, artists, artist_reader, out, max, offset);

	api_done(body, &doc);
	return count;
}

int subsonic_search_albums(const char *query, int offset, subsonic_album_t *out, int max) {
	if (!query || !*query || max <= 0) {
		return 0;
	}

	char encoded[512];
	http_url_encode(query, encoded, sizeof(encoded));

	char params[640];
	snprintf(params, sizeof(params), "query=%s&albumCount=%d&albumOffset=%d&songCount=0&artistCount=0", encoded, max,
			 offset < 0 ? 0 : offset);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("search3.view", params, &body, &doc)) {
		return -1;
	}

	int albums = json_path(&doc, response(&doc), "searchResult3.album");
	int count = read_slice(&doc, albums, album_reader, out, max, 0);

	api_done(body, &doc);
	return count;
}

int subsonic_search_artists(const char *query, int offset, subsonic_artist_t *out, int max) {
	if (!query || !*query || max <= 0) {
		return 0;
	}

	char encoded[512];
	http_url_encode(query, encoded, sizeof(encoded));

	char params[640];
	snprintf(params, sizeof(params), "query=%s&artistCount=%d&artistOffset=%d&songCount=0&albumCount=0", encoded, max,
			 offset < 0 ? 0 : offset);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("search3.view", params, &body, &doc)) {
		return -1;
	}

	int artists = json_path(&doc, response(&doc), "searchResult3.artist");
	int count = read_slice(&doc, artists, artist_reader, out, max, 0);

	api_done(body, &doc);
	return count;
}

bool subsonic_set_star(subsonic_star_kind_t kind, const char *id, bool starred) {
	if (!id || !*id) {
		set_error("%s", tr("This item has no identifier."));
		return false;
	}

	char encoded[SUBSONIC_ID_MAX * 3 + 1];
	http_url_encode(id, encoded, sizeof(encoded));

	const char *key = kind == SUBSONIC_STAR_ALBUM ? "albumId" : (kind == SUBSONIC_STAR_ARTIST ? "artistId" : "id");
	char params[SUBSONIC_ID_MAX * 3 + 32];
	snprintf(params, sizeof(params), "%s=%s", key, encoded);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call(starred ? "star.view" : "unstar.view", params, &body, &doc)) {
		return false;
	}
	api_done(body, &doc);
	return true;
}

bool subsonic_scrobble(const char *song_id, bool submission) {
	if (!scrobble_on) {
		return true;
	}
	if (!song_id || !*song_id) {
		set_error("%s", tr("This track has no identifier."));
		return false;
	}

	char encoded[SUBSONIC_ID_MAX * 3 + 1];
	http_url_encode(song_id, encoded, sizeof(encoded));

	char params[SUBSONIC_ID_MAX * 3 + 64];
	snprintf(params, sizeof(params), "id=%s&submission=%s&time=%lld", encoded, submission ? "true" : "false",
			 (long long)time(NULL) * 1000);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("scrobble.view", params, &body, &doc)) {
		return false;
	}
	api_done(body, &doc);
	return true;
}

int subsonic_get_genres(subsonic_genre_t *out, int max) {
	if (max <= 0) {
		return 0;
	}

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getGenres.view", NULL, &body, &doc)) {
		return -1;
	}

	int genres = json_path(&doc, response(&doc), "genres.genre");
	int count = read_slice(&doc, genres, genre_reader, out, max, 0);

	api_done(body, &doc);
	return count;
}

int subsonic_get_songs_by_genre(const char *genre, int offset, subsonic_song_t *out, int max) {
	if (!genre || !*genre || max <= 0) {
		return 0;
	}

	char encoded[512];
	http_url_encode(genre, encoded, sizeof(encoded));

	char params[640];
	snprintf(params, sizeof(params), "genre=%s&count=%d&offset=%d", encoded, max, offset < 0 ? 0 : offset);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getSongsByGenre.view", params, &body, &doc)) {
		return -1;
	}

	int songs = json_path(&doc, response(&doc), "songsByGenre.song");
	int count = read_slice(&doc, songs, song_reader, out, max, 0);

	api_done(body, &doc);
	return count;
}

bool subsonic_get_artist_info(const char *artist_id, char *out, size_t size) {
	if (out && size) {
		out[0] = '\0';
	}
	if (!artist_id || !*artist_id) {
		return false;
	}

	char encoded[SUBSONIC_ID_MAX * 3 + 1];
	http_url_encode(artist_id, encoded, sizeof(encoded));

	char params[SUBSONIC_ID_MAX * 3 + 32];
	snprintf(params, sizeof(params), "id=%s", encoded);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getArtistInfo2.view", params, &body, &doc)) {
		return false;
	}

	int info = json_path(&doc, response(&doc), "artistInfo2");
	bool ok = info >= 0 && json_obj_str(&doc, info, "biography", out, size) && out[0];

	api_done(body, &doc);
	return ok;
}

bool subsonic_get_lyrics(const char *artist, const char *title, char *out, size_t size) {
	if (out && size) {
		out[0] = '\0';
	}
	if (!title || !*title) {
		return false;
	}

	char artist_enc[512];
	char title_enc[512];
	http_url_encode(artist ? artist : "", artist_enc, sizeof(artist_enc));
	http_url_encode(title, title_enc, sizeof(title_enc));

	char params[1088];
	snprintf(params, sizeof(params), "artist=%s&title=%s", artist_enc, title_enc);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("getLyrics.view", params, &body, &doc)) {
		return false;
	}

	int lyrics = json_path(&doc, response(&doc), "lyrics");
	bool ok = lyrics >= 0 && json_obj_str(&doc, lyrics, "value", out, size) && out[0];

	api_done(body, &doc);
	return ok;
}

bool subsonic_create_playlist(const char *name, char *new_id, size_t size) {
	if (!name || !*name) {
		set_error("%s", tr("The playlist needs a name."));
		return false;
	}
	if (new_id && size) {
		new_id[0] = '\0';
	}

	char encoded[512];
	http_url_encode(name, encoded, sizeof(encoded));

	char params[640];
	snprintf(params, sizeof(params), "name=%s", encoded);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("createPlaylist.view", params, &body, &doc)) {
		return false;
	}

	int playlist = json_path(&doc, response(&doc), "playlist");
	if (new_id && size && playlist >= 0) {
		json_obj_str(&doc, playlist, "id", new_id, size);
	}

	api_done(body, &doc);
	return true;
}

bool subsonic_delete_playlist(const char *playlist_id) {
	if (!playlist_id || !*playlist_id) {
		set_error("%s", tr("This playlist has no identifier."));
		return false;
	}

	char encoded[SUBSONIC_ID_MAX * 3 + 1];
	http_url_encode(playlist_id, encoded, sizeof(encoded));

	char params[SUBSONIC_ID_MAX * 3 + 32];
	snprintf(params, sizeof(params), "id=%s", encoded);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("deletePlaylist.view", params, &body, &doc)) {
		return false;
	}
	api_done(body, &doc);
	return true;
}

bool subsonic_playlist_add_song(const char *playlist_id, const char *song_id) {
	if (!playlist_id || !*playlist_id || !song_id || !*song_id) {
		set_error("%s", tr("This item has no identifier."));
		return false;
	}

	char pl[SUBSONIC_ID_MAX * 3 + 1];
	char song[SUBSONIC_ID_MAX * 3 + 1];
	http_url_encode(playlist_id, pl, sizeof(pl));
	http_url_encode(song_id, song, sizeof(song));

	char params[2 * SUBSONIC_ID_MAX * 3 + 64];
	snprintf(params, sizeof(params), "playlistId=%s&songIdToAdd=%s", pl, song);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("updatePlaylist.view", params, &body, &doc)) {
		return false;
	}
	api_done(body, &doc);
	return true;
}

bool subsonic_playlist_remove_song(const char *playlist_id, int index) {
	if (!playlist_id || !*playlist_id || index < 0) {
		set_error("%s", tr("This playlist has no identifier."));
		return false;
	}

	char encoded[SUBSONIC_ID_MAX * 3 + 1];
	http_url_encode(playlist_id, encoded, sizeof(encoded));

	char params[SUBSONIC_ID_MAX * 3 + 64];
	snprintf(params, sizeof(params), "playlistId=%s&songIndexToRemove=%d", encoded, index);

	char *body = NULL;
	json_doc_t doc;
	if (!api_call("updatePlaylist.view", params, &body, &doc)) {
		return false;
	}
	api_done(body, &doc);
	return true;
}

// ---------------------------------------------------------------------------
// addresses
// ---------------------------------------------------------------------------

static bool song_url(const subsonic_song_t *song, const char *endpoint, const char *extra, char *out, size_t size) {
	if (!song || !song->id[0]) {
		set_error("%s", tr("This track has no identifier."));
		return false;
	}
	if (!subsonic_logged_in()) {
		set_error("%s", tr("Sign in to your Subsonic server first."));
		return false;
	}

	char encoded[SUBSONIC_ID_MAX * 3 + 1];
	http_url_encode(song->id, encoded, sizeof(encoded));

	char params[SUBSONIC_ID_MAX * 3 + 32];
	snprintf(params, sizeof(params), "id=%s%s", encoded, extra ? extra : "");

	return build_url(base_url, username, salt, token, endpoint, params, out, size);
}

bool subsonic_stream_url(const subsonic_song_t *song, char *out, size_t size) {
	// format=raw asks for the file as it is: no transcoding, so a FLAC stays a
	// FLAC. This is the chosen quality, and it is also the cheapest thing the
	// server can do -- it only has to serve bytes.
	return song_url(song, "stream.view", "&format=raw", out, size);
}

bool subsonic_download_url(const subsonic_song_t *song, char *out, size_t size) {
	return song_url(song, "download.view", NULL, out, size);
}

bool subsonic_cover_url(const char *cover_id, int pixels, char *out, size_t size) {
	if (!cover_id || !*cover_id) {
		return false;
	}
	if (!subsonic_logged_in()) {
		set_error("%s", tr("Sign in to your Subsonic server first."));
		return false;
	}

	char encoded[SUBSONIC_ID_MAX * 3 + 1];
	http_url_encode(cover_id, encoded, sizeof(encoded));

	char params[SUBSONIC_ID_MAX * 3 + 32];
	if (pixels > 0) {
		snprintf(params, sizeof(params), "id=%s&size=%d", encoded, pixels);
	} else {
		snprintf(params, sizeof(params), "id=%s", encoded);
	}

	return build_url(base_url, username, salt, token, "getCoverArt.view", params, out, size);
}
