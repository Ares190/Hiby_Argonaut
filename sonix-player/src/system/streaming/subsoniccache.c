#include "subsoniccache.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <pthread.h>

#include "src/system/core/lang.h"
#include "src/system/core/utils.h"
#include "src/system/decode/growfile.h"
#include "src/system/net/http.h"
#include "src/system/streaming/streamturn.h"

#define FETCH_TIMEOUT_SECS 20
#define FETCH_CHUNK 32768

static char cache_dir[512];

static __thread char last_error[192];

const char *subsoniccache_last_error(void) { return last_error; }

static void set_error(const char *what) { snprintf(last_error, sizeof(last_error), "%s", what ? what : ""); }

void subsoniccache_abandon_all(void);

static void register_abandon_once(void) {
	static bool done;
	if (!done) {
		done = true;
		streamturn_register_abandon(subsoniccache_abandon_all);
	}
}

void subsoniccache_set_root(const char *sd_root) {
	register_abandon_once();
	if (!sd_root || !*sd_root) {
		cache_dir[0] = '\0';
		return;
	}
	snprintf(cache_dir, sizeof(cache_dir), "%s/%s", sd_root, SUBSONICCACHE_DIR);
}

bool subsoniccache_ready(void) { return cache_dir[0] != '\0'; }

// FNV-1a, 64 bits. The identifier is opaque and may hold anything a file name
// cannot, so it never reaches the file system: only this hash does. Adding one
// keeps 0 free to mean "no track".
subsonic_key_t subsoniccache_key(const char *song_id) {
	unsigned long long hash = 1469598103934665603ULL;
	const unsigned char *p = (const unsigned char *)(song_id ? song_id : "");
	while (*p) {
		hash ^= *p++;
		hash *= 1099511628211ULL;
	}
	return hash ? hash : 1ULL;
}

// The suffix tells the decoder what it is opening: nothing plays a FLAC named
// .bin. Anything outside this small set falls back to flac, which is what the
// service normally serves.
static const char *extension_for(const char *suffix) {
	if (!suffix || !*suffix) {
		return "flac";
	}
	if (strcasecmp(suffix, "mp3") == 0) {
		return "mp3";
	}
	if (strcasecmp(suffix, "m4a") == 0 || strcasecmp(suffix, "aac") == 0 || strcasecmp(suffix, "mp4") == 0 ||
		strcasecmp(suffix, "m4b") == 0 || strcasecmp(suffix, "alac") == 0) {
		return "m4a";
	}
	if (strcasecmp(suffix, "wav") == 0) {
		return "wav";
	}
	if (strcasecmp(suffix, "ogg") == 0 || strcasecmp(suffix, "oga") == 0) {
		return "ogg";
	}
	if (strcasecmp(suffix, "opus") == 0) {
		return "opus";
	}
	if (strcasecmp(suffix, "wma") == 0) {
		return "wma";
	}
	if (strcasecmp(suffix, "dsf") == 0 || strcasecmp(suffix, "dff") == 0) {
		return "dsf";
	}
	if (strcasecmp(suffix, "ape") == 0) {
		return "ape";
	}
	if (strcasecmp(suffix, "wv") == 0) {
		return "wv";
	}
	if (strcasecmp(suffix, "aiff") == 0 || strcasecmp(suffix, "aif") == 0) {
		return "aiff";
	}
	if (strcasecmp(suffix, "mpc") == 0) {
		return "mpc";
	}
	return "flac";
}

void subsoniccache_path(subsonic_key_t key, const char *suffix, char *out, size_t size) {
	if (!out || size == 0) {
		return;
	}
	if (!subsoniccache_ready()) {
		out[0] = '\0';
		return;
	}
	snprintf(out, size, "%.400s/%016llx.%s", cache_dir, key, extension_for(suffix));
}

static void marker_path(const char *path, char *out, size_t size) {
	snprintf(out, size, "%.500s.incompleto", path);
}

bool subsoniccache_has(subsonic_key_t key, const char *suffix, char *out, size_t size) {
	char path[512];
	subsoniccache_path(key, suffix, path, sizeof(path));
	if (!path[0]) {
		return false;
	}

	char marker[544];
	marker_path(path, marker, sizeof(marker));
	struct stat unused;
	if (stat(marker, &unused) == 0) {
		return false; // interrupted: download it again
	}

	struct stat st;
	if (stat(path, &st) != 0 || st.st_size == 0) {
		return false;
	}
	if (out && size) {
		snprintf(out, size, "%s", path);
	}
	return true;
}

bool subsoniccache_find(subsonic_key_t key, char *out, size_t size) {
	if (!subsoniccache_ready()) {
		if (out && size) {
			out[0] = '\0';
		}
		return false;
	}

	// The directory rather than a list of suffixes: the server decides the
	// container (flac, mp3, dsf...), and a name the list does not know would
	// make a perfectly good track look missing.
	char prefix[32];
	snprintf(prefix, sizeof(prefix), "%016llx.", key);

	DIR *d = opendir(cache_dir);
	if (!d) {
		if (out && size) {
			out[0] = '\0';
		}
		return false;
	}

	char found[640];
	found[0] = '\0';
	struct dirent *e;
	while ((e = readdir(d)) != NULL) {
		if (strncmp(e->d_name, prefix, strlen(prefix)) != 0) {
			continue;
		}
		const char *ext = e->d_name + strlen(prefix);
		if (!*ext || strstr(e->d_name, ".tags") || strstr(e->d_name, ".jpg") || strstr(e->d_name, ".incompleto")) {
			continue;
		}
		char path[640];
		if ((size_t)snprintf(path, sizeof(path), "%s/%s", cache_dir, e->d_name) >= sizeof(path)) {
			continue;
		}
		char marker[672];
		snprintf(marker, sizeof(marker), "%s.incompleto", path);
		struct stat unused;
		if (stat(marker, &unused) == 0) {
			continue; // interrupted: not usable
		}
		struct stat st;
		if (stat(path, &st) != 0 || st.st_size == 0) {
			continue;
		}
		snprintf(found, sizeof(found), "%s", path);
		break;
	}
	closedir(d);

	if (found[0]) {
		if (out && size) {
			snprintf(out, size, "%s", found);
		}
		return true;
	}
	if (out && size) {
		out[0] = '\0';
	}
	return false;
}

static bool ensure_dir(void) {
	if (!subsoniccache_ready()) {
		return false;
	}

	char path[512];
	snprintf(path, sizeof(path), "%s", cache_dir);
	for (char *p = path + 1; *p; p++) {
		if (*p != '/') {
			continue;
		}
		*p = '\0';
		mkdir(path, 0777);
		*p = '/';
	}
	if (mkdir(path, 0777) != 0 && errno != EEXIST) {
		fprintf(stderr, "subsoniccache: cannot create %s: %s\n", path, strerror(errno));
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------------
// measuring and pruning
// ---------------------------------------------------------------------------

typedef struct {
	char name[64];
	long size;
	long atime;
} entry_t;

static int scan(entry_t *out, int max, long *total_out) {
	long total = 0;
	int count = 0;

	DIR *d = opendir(cache_dir);
	if (!d) {
		if (total_out) {
			*total_out = 0;
		}
		return 0;
	}

	struct dirent *e;
	while ((e = readdir(d)) != NULL) {
		if (e->d_name[0] == '.') {
			continue;
		}
		char path[640];
		if ((size_t)snprintf(path, sizeof(path), "%s/%s", cache_dir, e->d_name) >= sizeof(path)) {
			continue;
		}
		struct stat st;
		if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
			continue;
		}
		total += st.st_size;

		// What is coming down right now is not prunable, nor are its sidecar
		// files: the comparison is on the name without extension, so
		// "…ab.flac", "…ab.flac.tags" and "…ab.jpg" are all protected while
		// the audio grows.
		char stem[640];
		snprintf(stem, sizeof(stem), "%.500s/%.63s", cache_dir, e->d_name);
		char *dot = strrchr(stem + strlen(cache_dir) + 1, '.');
		if (dot) {
			*dot = '\0';
		}
		if (growfile_prefix_is_growing(stem)) {
			continue;
		}
		if (out && count < max && strlen(e->d_name) < sizeof(out[0].name)) {
			snprintf(out[count].name, sizeof(out[count].name), "%.63s", e->d_name);
			out[count].size = (long)st.st_size;
			out[count].atime = (long)st.st_atime;
			count++;
		}
	}
	closedir(d);

	if (total_out) {
		*total_out = total;
	}
	return count;
}

long subsoniccache_bytes(void) {
	if (!subsoniccache_ready()) {
		return 0;
	}
	long total = 0;
	scan(NULL, 0, &total);
	return total;
}

#define PRUNE_MAX_ENTRIES 512

static void prune(long keep_room_for) {
	entry_t *entries = malloc(sizeof(*entries) * PRUNE_MAX_ENTRIES);
	if (!entries) {
		return;
	}

	long total = 0;
	int count = scan(entries, PRUNE_MAX_ENTRIES, &total);
	if (total + keep_room_for <= SUBSONICCACHE_MAX_BYTES) {
		free(entries);
		return;
	}

	for (int i = 0; i < count; i++) {
		int oldest = i;
		for (int k = i + 1; k < count; k++) {
			if (entries[k].atime < entries[oldest].atime) {
				oldest = k;
			}
		}
		entry_t tmp = entries[i];
		entries[i] = entries[oldest];
		entries[oldest] = tmp;
	}

	for (int i = 0; i < count && total + keep_room_for > SUBSONICCACHE_MAX_BYTES; i++) {
		char path[640];
		snprintf(path, sizeof(path), "%.500s/%.63s", cache_dir, entries[i].name);
		if (remove(path) == 0) {
			total -= entries[i].size;
			printf("subsoniccache: removed %s (%ld KB)\n", entries[i].name, entries[i].size / 1024);
		}
	}

	free(entries);
}

static bool is_recent_stem(const char *stem);

static pthread_mutex_t protected_lock = PTHREAD_MUTEX_INITIALIZER;
static char protected_paths[SUBSONICCACHE_PROTECTED_MAX][512];
static int protected_count;

void subsoniccache_set_protected(const char *const *paths, int count) {
	pthread_mutex_lock(&protected_lock);
	protected_count = 0;
	for (int i = 0; i < count && protected_count < SUBSONICCACHE_PROTECTED_MAX; i++) {
		if (paths[i] && paths[i][0]) {
			snprintf(protected_paths[protected_count++], sizeof(protected_paths[0]), "%s", paths[i]);
		}
	}
	pthread_mutex_unlock(&protected_lock);
}

static bool is_protected_stem(const char *stem) {
	size_t len = strlen(stem);
	pthread_mutex_lock(&protected_lock);
	bool match = false;
	for (int i = 0; i < protected_count && !match; i++) {
		match = strncmp(protected_paths[i], stem, len) == 0;
	}
	pthread_mutex_unlock(&protected_lock);
	return match;
}

static void clear_files(bool keep_playing) {
	if (!subsoniccache_ready()) {
		return;
	}
	DIR *d = opendir(cache_dir);
	if (!d) {
		return;
	}
	int removed = 0;
	struct dirent *e;
	while ((e = readdir(d)) != NULL) {
		if (e->d_name[0] == '.') {
			continue;
		}
		char path[640];
		if ((size_t)snprintf(path, sizeof(path), "%s/%s", cache_dir, e->d_name) >= sizeof(path)) {
			continue;
		}
		if (keep_playing) {
			char stem[640];
			snprintf(stem, sizeof(stem), "%.500s/%.63s", cache_dir, e->d_name);
			char *dot = strrchr(stem + strlen(cache_dir) + 1, '.');
			if (dot) {
				*dot = '\0';
			}
			if (growfile_prefix_is_growing(stem) || is_protected_stem(stem) || is_recent_stem(stem)) {
				continue;
			}
		}
		if (remove(path) == 0) {
			removed++;
		}
	}
	closedir(d);
	printf("subsoniccache: cleared (%d files)\n", removed);
}

void subsoniccache_clear(void) { clear_files(false); }

static int played_since_clear;

#define RECENT_MAX 8
static pthread_mutex_t recent_lock = PTHREAD_MUTEX_INITIALIZER;
static char recent_paths[RECENT_MAX][512];
static int recent_next;

static bool is_recent_stem(const char *stem) {
	size_t len = strlen(stem);
	pthread_mutex_lock(&recent_lock);
	bool match = false;
	for (int i = 0; i < RECENT_MAX && !match; i++) {
		match = recent_paths[i][0] && strncmp(recent_paths[i], stem, len) == 0;
	}
	pthread_mutex_unlock(&recent_lock);
	return match;
}

void subsoniccache_note_played(const char *path) {
	if (!subsoniccache_ready()) {
		return;
	}

	if (path && path[0]) {
		pthread_mutex_lock(&recent_lock);
		snprintf(recent_paths[recent_next], sizeof(recent_paths[0]), "%s", path);
		recent_next = (recent_next + 1) % RECENT_MAX;
		pthread_mutex_unlock(&recent_lock);
	}

	played_since_clear++;
	if (played_since_clear < SUBSONICCACHE_CLEAR_EVERY) {
		return;
	}
	played_since_clear = 0;
	printf("subsoniccache: %d tracks since the last sweep, cleaning up\n", SUBSONICCACHE_CLEAR_EVERY);
	clear_files(true);
}

void subsoniccache_clear_on_exit(void) {
	if (!subsoniccache_ready()) {
		return;
	}
	printf("subsoniccache: shutting down, clearing the cache\n");
	clear_files(false);
}

// ---------------------------------------------------------------------------
// sidecars
// ---------------------------------------------------------------------------

static bool read_tag(const char *path, const char *key, char *out, size_t size) {
	if (!out || size == 0) {
		return false;
	}
	out[0] = '\0';

	char tags[544];
	snprintf(tags, sizeof(tags), "%.500s.tags", path);
	FILE *f = fopen(tags, "r");
	if (!f) {
		return false;
	}

	size_t key_len = strlen(key);
	char line[512];
	bool found = false;
	while (!found && fgets(line, sizeof(line), f)) {
		if (strncmp(line, key, key_len) != 0 || line[key_len] != '=') {
			continue;
		}
		char *value = line + key_len + 1;
		char *end = value + strlen(value);
		while (end > value && (end[-1] == '\n' || end[-1] == '\r')) {
			*--end = '\0';
		}
		snprintf(out, size, "%s", value);
		found = out[0] != '\0';
	}
	fclose(f);
	return found;
}

bool subsoniccache_album_id(const char *path, char *out, size_t size) {
	if (!subsoniccache_owns(path)) {
		if (out && size) {
			out[0] = '\0';
		}
		return false;
	}
	return read_tag(path, "album_id", out, size);
}

bool subsoniccache_tag(const char *path, const char *key, char *out, size_t size) {
	if (!subsoniccache_owns(path) || !key || !out || size == 0) {
		if (out && size) {
			out[0] = '\0';
		}
		return false;
	}
	return read_tag(path, key, out, size);
}

bool subsoniccache_is_starred(const char *path) {
	char value[8] = "";
	return subsoniccache_tag(path, "starred", value, sizeof(value)) && value[0] == '1';
}

// The sidecar is a small list of `key=value` lines; this one line is rewritten
// in place, because the star changes long after the track was first prepared.
void subsoniccache_set_starred(const char *path, bool starred) {
	if (!subsoniccache_owns(path)) {
		return;
	}

	char tags[544];
	snprintf(tags, sizeof(tags), "%.500s.tags", path);

	FILE *f = fopen(tags, "r");
	if (!f) {
		return;
	}
	char text[2048];
	size_t len = fread(text, 1, sizeof(text) - 1, f);
	fclose(f);
	text[len] = '\0';

	char out[2048];
	size_t used = 0;
	bool wrote = false;
	for (char *line = text; line && *line;) {
		char *eol = strchr(line, '\n');
		size_t line_len = eol ? (size_t)(eol - line) : strlen(line);
		bool is_starred = line_len >= 8 && strncmp(line, "starred=", 8) == 0;
		if (is_starred) {
			// The one line rewritten, and only once: a file that somehow has
			// it twice keeps the first and loses the second.
			if (!wrote) {
				int n = snprintf(out + used, sizeof(out) - used, "starred=%d\n", starred ? 1 : 0);
				if (n > 0 && (size_t)n < sizeof(out) - used) {
					used += (size_t)n;
				}
				wrote = true;
			}
			line = eol ? eol + 1 : NULL;
			continue;
		}
		int n = snprintf(out + used, sizeof(out) - used, "%.*s\n", (int)line_len, line);
		if (n > 0 && (size_t)n < sizeof(out) - used) {
			used += (size_t)n;
		}
		line = eol ? eol + 1 : NULL;
	}
	if (!wrote) {
		int n = snprintf(out + used, sizeof(out) - used, "starred=%d\n", starred ? 1 : 0);
		if (n > 0 && (size_t)n < sizeof(out) - used) {
			used += (size_t)n;
		}
	}

	char tmp[560];
	snprintf(tmp, sizeof(tmp), "%s.tmp", tags);
	FILE *w = fopen(tmp, "w");
	if (!w) {
		return;
	}
	fwrite(out, 1, used, w);
	fclose(w);
	if (rename(tmp, tags) != 0) {
		remove(tmp);
	}
}

bool subsoniccache_song_id(const char *path, char *out, size_t size) {
	if (!subsoniccache_owns(path)) {
		if (out && size) {
			out[0] = '\0';
		}
		return false;
	}
	return read_tag(path, "subsonic_id", out, size);
}

// The key from the local path: the file name starts with sixteen hex digits,
// so it maps back without keeping state anywhere.
subsonic_key_t subsoniccache_key_from_path(const char *path) {
	if (!subsoniccache_owns(path)) {
		return 0;
	}
	const char *name = strrchr(path, '/');
	name = name ? name + 1 : path;
	for (int i = 0; i < 16; i++) {
		char c = name[i];
		bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
		if (!hex) {
			return 0;
		}
	}
	if (name[16] != '.') {
		return 0;
	}
	char *end = NULL;
	subsonic_key_t key = strtoull(name, &end, 16);
	return key;
}

const char *subsoniccache_dir(void) { return cache_dir[0] ? cache_dir : NULL; }

bool subsoniccache_owns(const char *path) {
	return path && cache_dir[0] && strncmp(path, cache_dir, strlen(cache_dir)) == 0;
}

// ---------------------------------------------------------------------------
// downloading
// ---------------------------------------------------------------------------

typedef struct {
	subsonic_key_t key;
	char path[512];
	char marker[544];
	http_stream_t stream;
	FILE *f;
	long done;
	long total;
	unsigned generation;
} download_t;

static unsigned generation = 1;
static pthread_mutex_t gen_lock = PTHREAD_MUTEX_INITIALIZER;

static void busy_acquire(void) { streamturn_acquire(); }
static void busy_release(void) { streamturn_release(); }

static void (*slow_start_cb)(int seconds);

void subsoniccache_set_slow_start_cb(void (*cb)(int seconds)) { slow_start_cb = cb; }

void subsoniccache_wait_idle(void) { streamturn_wait_idle(); }

static pthread_mutex_t active_lock = PTHREAD_MUTEX_INITIALIZER;
static http_stream_t *active_stream;
static subsonic_key_t active_key;

subsonic_key_t subsoniccache_downloading_key(void) {
	pthread_mutex_lock(&active_lock);
	subsonic_key_t key = active_key;
	pthread_mutex_unlock(&active_lock);
	return key;
}

static volatile bool network_wanted;

void subsoniccache_set_network_wanted(bool wanted) { network_wanted = wanted; }
bool subsoniccache_network_wanted(void) { return network_wanted; }

void subsoniccache_abandon_all(void) {
	pthread_mutex_lock(&gen_lock);
	generation++;
	pthread_mutex_unlock(&gen_lock);

	pthread_mutex_lock(&active_lock);
	if (active_stream) {
		http_stream_wake(active_stream);
	}
	pthread_mutex_unlock(&active_lock);
}

static unsigned current_generation(void) {
	pthread_mutex_lock(&gen_lock);
	unsigned value = generation;
	pthread_mutex_unlock(&gen_lock);
	return value;
}

static void clear_active(subsonic_key_t key) {
	pthread_mutex_lock(&active_lock);
	if (active_key == key) {
		active_key = 0;
	}
	pthread_mutex_unlock(&active_lock);
}

static void download_end(download_t *d, bool ok) {
	pthread_mutex_lock(&active_lock);
	if (active_stream == &d->stream) {
		active_stream = NULL;
	}
	if (active_key == d->key) {
		active_key = 0;
	}
	pthread_mutex_unlock(&active_lock);

	if (d->f) {
		if (fclose(d->f) != 0) {
			ok = false;
		}
		d->f = NULL;
	}
	http_stream_close(&d->stream);

	if (ok && d->total > 0 && d->done != d->total) {
		fprintf(stderr, "subsoniccache: %016llx cut short at %ld of %ld bytes\n", d->key, d->done, d->total);
		ok = false;
	}
	if (ok && d->done == 0) {
		ok = false;
	}

	growfile_finish(d->path, ok);

	if (ok) {
		remove(d->marker);
		printf("subsoniccache: %016llx complete (%ld KB)\n", d->key, d->done / 1024);
	} else {
		printf("subsoniccache: %016llx not completed\n", d->key);
	}

	busy_release();
	free(d);
}

static bool download_pump(download_t *d, long until, bool *finished) {
	char buf[FETCH_CHUNK];
	*finished = false;

	while (d->done < until || until == 0) {
		if (current_generation() != d->generation) {
			return false;
		}

		int n = http_stream_read(&d->stream, buf, (int)sizeof(buf));
		if (n < 0) {
			return false;
		}
		if (n == 0) {
			*finished = true;
			return true;
		}
		if (fwrite(buf, 1, (size_t)n, d->f) != (size_t)n) {
			fprintf(stderr, "subsoniccache: write failed (card full?)\n");
			return false;
		}

		fflush(d->f);
		d->done += n;
		growfile_progress(d->path, d->done);

		if (until == 0 && *finished) {
			break;
		}
	}
	return true;
}

static void *download_thread(void *arg) {
	thread_be_background("subsonic download");

	download_t *d = arg;
	bool finished = false;
	bool ok = download_pump(d, 0, &finished);
	download_end(d, ok && finished);
	return NULL;
}

bool subsoniccache_start(subsonic_key_t key, const char *suffix, const char *url, int duration_secs, char *out,
						 size_t size) {
	if (!out || size == 0) {
		return false;
	}
	out[0] = '\0';
	set_error("");

	if (!subsoniccache_ready()) {
		fprintf(stderr, "subsoniccache: no card to write to\n");
		set_error(tr("download_no_card"));
		return false;
	}
	if (!url || !*url) {
		set_error(tr("subsonic_no_track_address"));
		return false;
	}

	if (subsoniccache_has(key, suffix, out, size)) {
		return true;
	}

	if (!ensure_dir()) {
		set_error(tr("cache_folder_failed"));
		return false;
	}

	download_t *d = calloc(1, sizeof(*d));
	if (!d) {
		set_error(tr("out_of_memory"));
		return false;
	}
	d->key = key;
	subsoniccache_path(key, suffix, d->path, sizeof(d->path));
	marker_path(d->path, d->marker, sizeof(d->marker));

	if (growfile_is_growing(d->path)) {
		snprintf(out, size, "%.500s", d->path);
		free(d);
		return true;
	}

	busy_acquire();

	d->generation = current_generation();

	pthread_mutex_lock(&active_lock);
	active_key = d->key;
	pthread_mutex_unlock(&active_lock);

	if (!http_stream_open(&d->stream, url, FETCH_TIMEOUT_SECS)) {
		const char *why = http_last_error();
		fprintf(stderr, "subsoniccache: %016llx does not open%s%s\n", key, why && why[0] ? ": " : "",
				why && why[0] ? why : "");
		set_error(why && why[0] ? why : tr("subsonic_cannot_connect"));
		clear_active(d->key);
		busy_release();
		free(d);
		return false;
	}

	d->total = d->stream.content_length;
	prune(d->total > 0 ? d->total : 0);

	FILE *marker = fopen(d->marker, "wb");
	if (marker) {
		fclose(marker);
	}

	d->f = fopen(d->path, "wb");
	if (!d->f) {
		fprintf(stderr, "subsoniccache: %s does not open for writing: %s\n", d->path, strerror(errno));
		set_error(errno == ENOSPC ? tr("card_full") : tr("card_write_failed"));
		http_stream_close(&d->stream);
		clear_active(d->key);
		busy_release();
		free(d);
		return false;
	}

	pthread_mutex_lock(&active_lock);
	active_stream = &d->stream;
	active_key = d->key;
	pthread_mutex_unlock(&active_lock);

	growfile_announce(d->path, d->total);

	long want = STREAM_PREBUFFER;
	if (d->total > 0 && d->total < want) {
		want = d->total;
	}

	long probe = want < STREAM_PROBE ? want : STREAM_PROBE;
	struct timespec t0;
	clock_gettime(CLOCK_MONOTONIC, &t0);

	bool finished = false;
	if (!download_pump(d, probe, &finished)) {
		set_error(current_generation() != d->generation ? tr("download_cancelled") : tr("download_interrupted"));
		download_end(d, false);
		return false;
	}

	if (!finished && d->total > 0 && duration_secs > 0) {
		struct timespec t1;
		clock_gettime(CLOCK_MONOTONIC, &t1);
		double elapsed = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;

		double measured = elapsed > 0.3 ? d->done / elapsed : 0.0;
		double required = (double)d->total / duration_secs;

		if (required > 0) {
			long floor_bytes = (long)(required * STREAM_HEAD_SECS);
			if (floor_bytes > want) {
				want = floor_bytes;
			}
			if (want > d->total) {
				want = d->total;
			}
		}

		if (measured > 0 && required > 0) {
			double head = (double)d->total * (1.0 - measured / (required * 1.2));
			double cap = required * STREAM_HEAD_MAX_SECS;
			if (head > cap) {
				head = cap;
			}
			if (head > want) {
				want = (long)head;
			}
			if (want > d->total) {
				want = d->total;
			}
			printf("subsoniccache: %016llx needs %.0f KB/s, the network gives %.0f -> starting with %ld KB of %ld\n",
				   key, required / 1024, measured / 1024, want / 1024, d->total / 1024);

			int wait_secs = (int)((want - d->done) / measured);
			if (wait_secs >= 2 && slow_start_cb) {
				slow_start_cb(wait_secs);
			}
		}
	}

	if (!finished && d->done < want && !download_pump(d, want, &finished)) {
		set_error(current_generation() != d->generation ? tr("download_cancelled") : tr("download_interrupted"));
		download_end(d, false);
		return false;
	}

	if (finished) {
		snprintf(out, size, "%.500s", d->path);
		download_end(d, true);
		return true;
	}

	snprintf(out, size, "%.500s", d->path);

	long started_done = d->done;
	long started_total = d->total;

	pthread_t thread;
	if (pthread_create(&thread, NULL, download_thread, d) != 0) {
		set_error(tr("cannot_start_the_download"));
		download_end(d, false);
		out[0] = '\0';
		return false;
	}
	pthread_detach(thread);

	printf("subsoniccache: %016llx starts at %ld KB of %ld KB\n", key, started_done / 1024,
		   started_total > 0 ? started_total / 1024 : 0);
	return true;
}

void subsoniccache_write_sidecars(subsonic_key_t key, const char *suffix, const char *title, const char *artist,
								  const char *album, const char *album_id, int track_number, const char *cover_url,
								  const char *song_id, bool starred) {
	if (!subsoniccache_ready()) {
		return;
	}

	char path[512];
	subsoniccache_path(key, suffix, path, sizeof(path));
	if (!path[0]) {
		return;
	}

	char tags[544];
	snprintf(tags, sizeof(tags), "%.500s.tags", path);

	char tags_tmp[560];
	snprintf(tags_tmp, sizeof(tags_tmp), "%s.tmp", tags);
	FILE *f = fopen(tags_tmp, "w");
	if (f) {
		fprintf(f, "title=%s\n", title ? title : "");
		fprintf(f, "artist=%s\n", artist ? artist : "");
		fprintf(f, "album=%s\n", album ? album : "");
		fprintf(f, "album_id=%s\n", album_id ? album_id : "");
		fprintf(f, "track=%d\n", track_number);
		fprintf(f, "subsonic_id=%s\n", song_id ? song_id : "");
		fprintf(f, "starred=%d\n", starred ? 1 : 0);
		fclose(f);
		if (rename(tags_tmp, tags) != 0) {
			remove(tags_tmp);
		}
	}

	if (!cover_url || !*cover_url) {
		return;
	}

	char cover[544];
	const char *dot = strrchr(path, '.');
	snprintf(cover, sizeof(cover), "%.*s.jpg", dot ? (int)(dot - path) : (int)strlen(path), path);

	struct stat st;
	if (stat(cover, &st) == 0 && st.st_size > 0) {
		return;
	}

	char *body = NULL;
	size_t len = 0;
	if (!http_get(cover_url, &body, &len, 4 * 1024 * 1024, FETCH_TIMEOUT_SECS) || !body) {
		return;
	}

	FILE *img = fopen(cover, "wb");
	if (img) {
		fwrite(body, 1, len, img);
		fclose(img);
	}
	free(body);
}
