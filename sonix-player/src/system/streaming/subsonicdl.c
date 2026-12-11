#include "subsonicdl.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "src/system/core/utils.h"
#include "src/system/device/system.h"
#include "src/system/net/http.h"
#include "src/system/streaming/podcastdl.h"

#define DL_TIMEOUT_SECS 20
#define DL_CHUNK 32768
#define DL_NAME_MAX 150

typedef struct {
	subsonic_song_t song;
	char folder[1024]; // artist/album, the cover lives here
	char path[1024];
	char part[1088];
	char cover_url[SUBSONIC_URL_MAX];
} job_t;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static subsonicdl_state_t state = SUBSONICDL_IDLE;
static long long bytes_done;
static long long bytes_total;
static volatile bool cancel_asked;
static http_stream_t *active_stream; // guarded by `lock`
static void (*done_cb)(bool ok, const char *path);

static char root[512];

const char *subsonicdl_root(void) {
	const char *sd = storage_sd_root();
	if (!sd || !sd[0]) {
		root[0] = '\0';
	} else {
		snprintf(root, sizeof(root), "%.460s/%s", sd, SUBSONICDL_FOLDER);
	}
	return root;
}

void subsonicdl_safe_name(const char *title, const char *fallback, char *out, size_t size) {
	podcastdl_safe_name(title, fallback, out, size);
}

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

// mkdir -p over every level of `path`. Existing directories are fine.
static bool make_dirs(const char *path) {
	char work[1024];
	snprintf(work, sizeof(work), "%s", path);
	for (char *p = work + 1; *p; p++) {
		if (*p != '/') {
			continue;
		}
		*p = '\0';
		mkdir(work, 0755);
		*p = '/';
	}
	if (mkdir(work, 0755) != 0 && errno != EEXIST) {
		return false;
	}
	struct stat st;
	return stat(work, &st) == 0 && S_ISDIR(st.st_mode);
}

bool subsonicdl_path(const subsonic_song_t *song, char *out, size_t size) {
	if (!song || !out || size == 0) {
		return false;
	}
	const char *base = subsonicdl_root();
	if (!base[0]) {
		out[0] = '\0';
		return false;
	}

	char artist[DL_NAME_MAX + 1];
	char album[DL_NAME_MAX + 1];
	char title[DL_NAME_MAX + 1];
	subsonicdl_safe_name(song->artist, "Unknown artist", artist, sizeof(artist));
	subsonicdl_safe_name(song->album, "Unknown album", album, sizeof(album));
	subsonicdl_safe_name(song->title, song->id, title, sizeof(title));

	if (song->track > 0) {
		int n = snprintf(out, size, "%s/%s/%s/%02d - %s.%s", base, artist, album, song->track, title,
						 extension_for(song->suffix));
		return n > 0 && (size_t)n < size;
	}
	int n = snprintf(out, size, "%s/%s/%s/%s.%s", base, artist, album, title, extension_for(song->suffix));
	return n > 0 && (size_t)n < size;
}

bool subsonicdl_exists(const subsonic_song_t *song) {
	char path[1024];
	struct stat st;
	return subsonicdl_path(song, path, sizeof(path)) && stat(path, &st) == 0 && st.st_size > 0;
}

static void set_state(subsonicdl_state_t s) {
	pthread_mutex_lock(&lock);
	state = s;
	pthread_mutex_unlock(&lock);
}

// The album's artwork, once per folder: cover.jpg or cover.png by what the
// bytes are, which is what the player and the thumbnails look for.
static void fetch_cover(const char *folder, const char *url) {
	if (!url || !url[0]) {
		return;
	}
	char jpg[1088], png[1088];
	snprintf(jpg, sizeof(jpg), "%s/cover.jpg", folder);
	snprintf(png, sizeof(png), "%s/cover.png", folder);
	struct stat st;
	if (stat(jpg, &st) == 0 || stat(png, &st) == 0) {
		return;
	}
	char *body = NULL;
	size_t len = 0;
	if (!http_get(url, &body, &len, 8 * 1024 * 1024, DL_TIMEOUT_SECS) || !body || len < 8) {
		free(body);
		return;
	}
	const unsigned char *b = (const unsigned char *)body;
	const char *dest = NULL;
	if (b[0] == 0xFF && b[1] == 0xD8) {
		dest = jpg;
	} else if (b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G') {
		dest = png;
	}
	if (dest) {
		FILE *f = fopen(dest, "wb");
		if (f) {
			bool ok = fwrite(body, 1, len, f) == len;
			if (fclose(f) != 0 || !ok) {
				remove(dest);
			}
		}
	}
	free(body);
}

static bool download_body(job_t *job, const char *url) {
	http_stream_t *st = calloc(1, sizeof(*st));
	if (!st) {
		return false;
	}
	if (!http_stream_open(st, url, DL_TIMEOUT_SECS)) {
		fprintf(stderr, "subsonicdl: %s does not open\n", url);
		free(st);
		return false;
	}

	pthread_mutex_lock(&lock);
	bytes_total = st->content_length > 0 ? st->content_length : 0;
	active_stream = st;
	pthread_mutex_unlock(&lock);

	bool ok = false;
	FILE *f = cancel_asked ? NULL : fopen(job->part, "wb");
	if (f) {
		char *buf = malloc(DL_CHUNK);
		ok = buf != NULL;
		long long done = 0;
		while (ok && !cancel_asked) {
			int n = http_stream_read(st, buf, DL_CHUNK);
			if (n < 0) {
				ok = false;
				break;
			}
			if (n == 0) {
				break;
			}
			if (fwrite(buf, 1, (size_t)n, f) != (size_t)n) {
				fprintf(stderr, "subsonicdl: write failed: %s\n", strerror(errno));
				ok = false;
				break;
			}
			done += n;
			pthread_mutex_lock(&lock);
			bytes_done = done;
			pthread_mutex_unlock(&lock);
		}
		free(buf);
		if (fclose(f) != 0) {
			ok = false;
		}
		if (cancel_asked || done == 0 || (bytes_total > 0 && done != bytes_total)) {
			ok = false;
		}
	}

	pthread_mutex_lock(&lock);
	active_stream = NULL;
	pthread_mutex_unlock(&lock);
	http_stream_close(st);
	free(st);
	return ok;
}

static void write_tags(const job_t *job) {
	char tags[1088];
	char tmp[1104];
	snprintf(tags, sizeof(tags), "%s.tags", job->path);
	snprintf(tmp, sizeof(tmp), "%s.tmp", tags);
	FILE *f = fopen(tmp, "w");
	if (!f) {
		return;
	}
	const subsonic_song_t *s = &job->song;
	fprintf(f, "title=%s\n", s->title);
	fprintf(f, "artist=%s\n", s->artist);
	fprintf(f, "album=%s\n", s->album);
	fprintf(f, "album_id=%s\n", s->album_id);
	fprintf(f, "track=%d\n", s->track);
	fprintf(f, "subsonic_id=%s\n", s->id);
	bool ok = fclose(f) == 0;
	if (!ok || rename(tmp, tags) != 0) {
		remove(tmp);
	}
}

static void *download_main(void *arg) {
	job_t *job = arg;
	thread_be_low_priority("subsonic save");

	char url[SUBSONIC_URL_MAX];
	bool ok = subsonic_download_url(&job->song, url, sizeof(url)) && !cancel_asked && download_body(job, url);
	if (ok && rename(job->part, job->path) != 0) {
		fprintf(stderr, "subsonicdl: rename to %s failed: %s\n", job->path, strerror(errno));
		ok = false;
	}
	if (!ok) {
		remove(job->part);
	} else {
		write_tags(job);
		fetch_cover(job->folder, job->cover_url);
	}
	sync();

	printf("subsonicdl: %s %s\n", job->path, ok ? "complete" : cancel_asked ? "cancelled" : "failed");
	set_state(ok ? SUBSONICDL_DONE : cancel_asked ? SUBSONICDL_CANCELLED : SUBSONICDL_FAILED);
	if (done_cb) {
		done_cb(ok, job->path);
	}
	free(job);
	return NULL;
}

bool subsonicdl_owns(const char *path) {
	const char *base = subsonicdl_root();
	size_t n = strlen(base);
	return path && n > 0 && strncasecmp(path, base, n) == 0 && path[n] == '/';
}

bool subsonicdl_start(const subsonic_song_t *song) {
	if (!song || !song->id[0]) {
		return false;
	}
	pthread_mutex_lock(&lock);
	bool busy = state == SUBSONICDL_RUNNING;
	pthread_mutex_unlock(&lock);
	if (busy) {
		return false;
	}

	job_t *job = calloc(1, sizeof(*job));
	if (!job) {
		return false;
	}
	job->song = *song;
	if (!subsonicdl_path(song, job->path, sizeof(job->path))) {
		free(job);
		return false;
	}

	// The album folder is everything up to the file name.
	const char *name = strrchr(job->path, '/');
	if (!name) {
		free(job);
		return false;
	}
	name++;
	char filename[DL_NAME_MAX + 32];
	snprintf(filename, sizeof(filename), "%s", name);
	snprintf(job->folder, sizeof(job->folder), "%s", job->path);
	char *slash = strrchr(job->folder, '/');
	*slash = '\0';
	if (!make_dirs(job->folder)) {
		fprintf(stderr, "subsonicdl: cannot make %s\n", job->folder);
		free(job);
		return false;
	}

	int n = snprintf(job->part, sizeof(job->part), "%s/.%s.part", job->folder, filename);
	if (n < 0 || (size_t)n >= sizeof(job->part)) {
		fprintf(stderr, "subsonicdl: path too long for %s\n", job->path);
		free(job);
		return false;
	}

	if (!subsonic_cover_url(song->cover_id, 0, job->cover_url, sizeof(job->cover_url))) {
		job->cover_url[0] = '\0';
	}

	pthread_mutex_lock(&lock);
	state = SUBSONICDL_RUNNING;
	bytes_done = 0;
	bytes_total = 0;
	cancel_asked = false;
	pthread_mutex_unlock(&lock);

	pthread_t thread;
	pthread_attr_t attr;
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&attr, 256 * 1024);
	bool started = pthread_create(&thread, &attr, download_main, job) == 0;
	pthread_attr_destroy(&attr);
	if (!started) {
		free(job);
		set_state(SUBSONICDL_FAILED);
		return false;
	}
	return true;
}

void subsonicdl_cancel(void) {
	cancel_asked = true;
	pthread_mutex_lock(&lock);
	if (active_stream) {
		http_stream_wake(active_stream);
	}
	pthread_mutex_unlock(&lock);
}

subsonicdl_state_t subsonicdl_state(long long *done, long long *total) {
	pthread_mutex_lock(&lock);
	subsonicdl_state_t s = state;
	if (done) {
		*done = bytes_done;
	}
	if (total) {
		*total = bytes_total;
	}
	pthread_mutex_unlock(&lock);
	return s;
}

void subsonicdl_acknowledge(void) {
	pthread_mutex_lock(&lock);
	if (state != SUBSONICDL_RUNNING) {
		state = SUBSONICDL_IDLE;
	}
	pthread_mutex_unlock(&lock);
}

bool subsonicdl_busy(void) {
	pthread_mutex_lock(&lock);
	bool busy = state == SUBSONICDL_RUNNING;
	pthread_mutex_unlock(&lock);
	return busy;
}

void subsonicdl_set_done_cb(void (*cb)(bool ok, const char *path)) { done_cb = cb; }
