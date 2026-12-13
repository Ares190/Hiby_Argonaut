#include "subsonicpage.h"

#include <malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "src/gui/fonts/fonts.h"
#include "src/gui/library/browser.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/shell/confirm.h"
#include "src/gui/shell/gridpage.h"
#include "src/gui/zero/design.h"
#include "src/gui/zero/widgets.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/keyboard.h"
#include "src/gui/shell/popover.h"
#include "src/gui/shell/settingsrow.h"
#include "src/gui/shell/spinner.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/settings/musictiles.h"
#include "src/gui/shell/theme.h"
#include "src/gui/shell/toast.h"
#include "src/gui/streaming/qobuzart.h"
#include "src/gui/wireless/wifisettings.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/device/power.h"
#include "src/system/core/utils.h"
#include "src/system/decode/growfile.h"
#include "src/system/net/wifi.h"
#include "src/system/net/wifitransfer.h"
#include "src/system/playback/device_state.h"
#include "src/system/playback/playlist.h"
#include "src/system/streaming/streamturn.h"
#include "src/system/streaming/subsonic.h"
#include "src/system/streaming/subsoniccache.h"
#include "src/system/streaming/subsonicdl.h"
#include "src/system/device/system.h"

// ---------------------------------------------------------------------------
// Subsonic front end.
//
// Everything that talks to the network blocks, so it runs on one worker thread
// with one slot for the job to do; results come back through gui_post(), the
// bridge that is safe from another thread. See qobuzpage.c, whose shape this
// page follows.
// ---------------------------------------------------------------------------

#define SUBSONIC_PAGE_LIMIT 50
#define SUBSONIC_MAX_HELD (4 * SUBSONIC_PAGE_LIMIT)

static lv_obj_t *login_screen;
static lv_obj_t *list_screen;
static lv_obj_t *settings_screen;
static lv_obj_t *search_screen;
static lv_obj_t *downloads_screen;
static lv_obj_t *downloads_title_label;
static lv_obj_t *downloads_state_label;
static lv_obj_t *downloads_count_label;
static lv_obj_t *downloads_bar;

// Offline mode keeps the home page to what is already on the card, so a player
// with no network does not fill with rows that cannot open.
static bool offline_mode;

lv_obj_t *subsonic_screen;

typedef enum {
	JOB_NONE = 0,
	JOB_LOGIN,
	JOB_ARTISTS,
	JOB_ARTIST_ALBUMS,
	JOB_ALBUM_TRACKS,
	JOB_NEWEST,
	JOB_PLAYLISTS,
	JOB_PLAYLIST_TRACKS,
	JOB_RANDOM,
	JOB_ALBUMS,
	JOB_FAV_SONGS,
	JOB_FAV_ALBUMS,
	JOB_FAV_ARTISTS,
	JOB_SEARCH_SONGS,
	JOB_SEARCH_ALBUMS,
	JOB_SEARCH_ARTISTS,
	JOB_GENRES,
	JOB_GENRE_SONGS,
	JOB_ALL_TRACKS,
	JOB_ALBUM_ARTISTS,
	JOB_YEARS,
	JOB_YEAR_ALBUMS,
	JOB_FREQUENT,
	JOB_ARTIST_INFO,
	JOB_LYRICS,
	JOB_CREATE_PLAYLIST,
	JOB_DELETE_PLAYLIST,
	JOB_PLAYLIST_ADD,
	JOB_PLAYLIST_REMOVE,
	JOB_PLAY,
	JOB_ENQUEUE,
	JOB_STAR,
} job_kind_t;

typedef struct {
	job_kind_t kind;
	char url[SUBSONIC_SERVER_MAX];
	char text[SUBSONIC_TEXT_MAX];	// user name, or the title of the list
	char text2[SUBSONIC_TEXT_MAX]; // password, or the title for a lyrics lookup
	char id_text[SUBSONIC_ID_MAX]; // album, artist, playlist or song identifier
	int index;
	int offset;
	int star_kind; // subsonic_star_kind_t for JOB_STAR
	bool flag;	   // star on/off, or any other two-state job
} job_t;

static pthread_mutex_t job_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t job_ready = PTHREAD_COND_INITIALIZER;
static job_t pending;
static bool have_pending;
static bool worker_started;

static unsigned job_serial;

static subsonic_song_t result_songs[SUBSONIC_MAX_HELD];
static subsonic_album_t result_albums[SUBSONIC_MAX_HELD];
static subsonic_artist_t result_artists[SUBSONIC_MAX_HELD];
static subsonic_playlist_t result_playlists[SUBSONIC_MAX_HELD];
static subsonic_genre_t result_genres[SUBSONIC_MAX_HELD];
static subsonic_year_t result_years[SUBSONIC_MAX_HELD];
static char result_text_full[SUBSONIC_LONG_TEXT_MAX];
static int result_count;
static int result_from;
static job_kind_t result_kind;
static job_kind_t done_kind; // what the GUI callback is about
static bool done_star_removed;
static int done_star_index; // ...and which row it starred, to keep its answer
static subsonic_star_kind_t done_star_kind;
static char result_error[256];
static char result_title[SUBSONIC_TEXT_MAX];

static job_kind_t list_kind;

static bool page_more;
static bool page_loading;

// The list on screen, and the ones before it. Needed by the row menu, which
// can remove a favourite and has to reload the list afterwards.
static job_t current_list_job;
static bool have_current_list;

static void submit(const job_t *job) {
	pthread_mutex_lock(&job_lock);
	pending = *job;
	have_pending = true;
	job_serial++;
	pthread_cond_signal(&job_ready);
	pthread_mutex_unlock(&job_lock);
}

// ---------------------------------------------------------------------------
// the busy veil
// ---------------------------------------------------------------------------

static lv_obj_t *busy_layer;

static void busy_hide(void) {
	if (busy_layer) {
		lv_obj_set_hidden(busy_layer, true);
	}
}

static void busy_show(const char *text) {
	(void)text;
	if (!busy_layer) {
		return;
	}
	lv_obj_set_hidden(busy_layer, false);
	lv_obj_move_foreground(busy_layer);
}

static void build_busy_layer(void) {
	busy_layer = lv_obj_create(lv_layer_sys());
	lv_obj_set_size(busy_layer, lv_pct(100), lv_pct(100));
	lv_obj_set_pos(busy_layer, 0, 0);
	lv_obj_set_style_bg_color(busy_layer, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(busy_layer, LV_OPA_50, 0);
	lv_obj_set_style_border_width(busy_layer, 0, 0);
	lv_obj_set_style_radius(busy_layer, 0, 0);
	lv_obj_set_scrollable(busy_layer, false);
	lv_obj_set_hidden(busy_layer, true);
	lv_obj_set_flex_flow(busy_layer, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(busy_layer, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	lv_obj_t *spin = spinner_create(busy_layer, &icon_loader_big);
	lv_obj_set_style_image_recolor(spin, lv_color_white(), 0);
	lv_obj_set_style_image_recolor_opa(spin, LV_OPA_COVER, 0);
}

// ---------------------------------------------------------------------------
// the list
// ---------------------------------------------------------------------------

static lv_obj_t *list_container;
static lv_obj_t *list_title;
static lv_obj_t *list_empty;

static void rebuild_home(void);
static void row_clicked_cb(lv_event_t *e);
static void show_text_page(const char *title, const char *text);
static lv_obj_t *new_playlist_screen;
static void open_new_playlist_cb(lv_event_t *e);
static void list_tabs_update(void);
static void rows_window_update(void);
static int row_entry(int slot);
static void corner_place(lv_obj_t *button, gui_config_t *cfg, int slot);
static void run(const job_t *job, const char *waiting_text);

static lv_obj_t *list_play_btn;
static lv_obj_t *list_sort_btn;

// Which of the server's orderings the album list is running in. Only the
// album list has a button for this: every other list comes back in the one
// order the server keeps it in, and there is no asking for another.
static subsonic_album_order_t albums_order = SUBSONIC_ALBUMS_NAME;

static void albums_order_picked(void *user) {
	subsonic_album_order_t want = (subsonic_album_order_t)(intptr_t)user;
	if (want == albums_order) {
		return;
	}
	albums_order = want;
	job_t job = {0};
	job.kind = JOB_ALBUMS;
	run(&job, "loading");
}

static void list_sort_cb(lv_event_t *e) {
	if (switcher_back_drag_active() || player_sheet_drag_active()) {
		return;
	}
	if (list_kind != JOB_ALBUMS) {
		return;
	}
	// The four orders the server knows how to give its album list in, with the
	// one it is running in ticked.
	static const char *const label[4] = {"medialist_sort_name_az", "medialist_sort_added_new",
										 "medialist_sort_plays_most", "medialist_sort_random"};
	popover_item_t items[4];
	for (int i = 0; i < 4; i++) {
		items[i] = (popover_item_t){label[i], albums_order_picked, (void *)(intptr_t)i, i == (int)albums_order};
	}
	popover_show(lv_event_get_current_target(e), items, 4);
}
static gui_config_t *list_cfg;

// "1 albums" is the kind of detail that makes a page look machine-made, so the
// singular is its own key rather than a suffix: Spanish does not take an "s".
static const char *count_text(int n, const char *plural, const char *singular) {
	return tr(n == 1 ? singular : plural);
}

static void duration_text(int seconds, char *out, size_t size) {
	if (seconds <= 0) {
		out[0] = '\0';
		return;
	}
	snprintf(out, size, "%d:%02d", seconds / 60, seconds % 60);
}

static void run(const job_t *job, const char *waiting_text);

// The rows are the same size as the system player's own list rows: the same
// thumbnail, the same two text sizes. A reader moving between Música and
// Subsonic should not feel the rows get smaller underneath them.
#define ROW_THUMB 72

// --- cover art -------------------------------------------------------------

// The cards, and only ever this many of them: a list of any length is drawn
// with these, each filled again as the scroll brings another entry under it.
// A list of five thousand songs costs the same widgets as one of ten, and
// there is no ceiling on how far the reader can go.
#define ROW_POOL 14
#define ROW_H 88
// The gap settingsrow_page leaves between rows, taken here because the rows
// place themselves rather than being laid out by the page.
#define ROW_PITCH (ROW_H + 8)

static lv_obj_t *row_thumbs[ROW_POOL];
static char row_cover_url[ROW_POOL][QOBUZART_URL_MAX];
static cover_image_t row_images[ROW_POOL];
static bool row_has_image[ROW_POOL];
static bool row_art_failed[ROW_POOL];
// The entry each card in the pool is showing, or -1 for a card showing none.
static int row_bound[ROW_POOL];

// The token that claims the shared cover slots: only its address matters.
static const char subsonic_art_owner;

static int slot_owner[QOBUZART_SLOTS];
static lv_timer_t *art_timer;
static lv_timer_t *queue_watch_timer;
static lv_timer_t *downloads_timer;

static bool art_any_pending(void) {
	for (int i = 0; i < QOBUZART_SLOTS; i++) {
		if (slot_owner[i] >= 0) {
			return true;
		}
	}
	return false;
}

static void art_wake(void) {
	if (art_timer) {
		lv_timer_resume(art_timer);
	}
}

static void art_release_slot(int slot) {
	if (slot < 0 || slot >= QOBUZART_SLOTS) {
		return;
	}
	qobuzart_release(&subsonic_art_owner, slot);
	slot_owner[slot] = -1;
}

static void art_request_visible(void);

static void art_poll_cb(lv_timer_t *timer) {
	bool freed = false;
	if (!art_any_pending()) {
		lv_timer_pause(timer);
		return;
	}

	for (int slot = 0; slot < QOBUZART_SLOTS; slot++) {
		int row = slot_owner[slot];
		if (row < 0 || row >= ROW_POOL || !row_thumbs[row]) {
			continue;
		}
		cover_image_t image;
		bool finished = false;
		if (!qobuzart_take(&subsonic_art_owner, slot, &image, &finished)) {
			if (finished) {
				row_art_failed[row] = true;
				freed = true;
				slot_owner[slot] = -1;
			}
			continue;
		}

		cover_free(&row_images[row]);
		row_images[row] = image;
		row_has_image[row] = true;
		lv_obj_remove_style(row_thumbs[row], &theme_style_icon, 0);
		lv_obj_set_style_image_recolor_opa(row_thumbs[row], LV_OPA_TRANSP, 0);
		lv_obj_set_style_radius(row_thumbs[row], 6, 0);
		lv_obj_set_style_clip_corner(row_thumbs[row], true, 0);
		lv_image_set_src(row_thumbs[row], &row_images[row].dsc);

		slot_owner[slot] = -1;
		freed = true;
	}

	if (freed) {
		art_request_visible();
	}
}

static void art_request_visible(void) {
	// Every card in the pool is on screen -- that is what the pool is -- so
	// what needs a picture is simply every card with a cover to ask for.
	for (int row = 0; row < ROW_POOL; row++) {
		if (row_bound[row] < 0 || !row_thumbs[row] || row_has_image[row] || row_art_failed[row] ||
			!row_cover_url[row][0]) {
			continue;
		}

		bool queued = false;
		for (int slot = 0; slot < QOBUZART_SLOTS && !queued; slot++) {
			queued = slot_owner[slot] == row;
		}
		if (queued) {
			continue;
		}

		int free_slot = -1;
		for (int slot = 0; slot < QOBUZART_SLOTS && free_slot < 0; slot++) {
			if (slot_owner[slot] < 0) {
				free_slot = slot;
			}
		}
		if (free_slot < 0) {
			return;
		}

		slot_owner[free_slot] = row;
		art_wake();
		qobuzart_request(&subsonic_art_owner, free_slot, row_cover_url[row], ROW_THUMB);
	}
}

static void maybe_load_more(void);

static void list_scrolled_cb(lv_event_t *e) {
	(void)e;
	rows_window_update();
	art_request_visible();
	maybe_load_more();
}

static void art_forget_rows(void) {
	for (int slot = 0; slot < QOBUZART_SLOTS; slot++) {
		art_release_slot(slot);
	}
	// The cards themselves outlive the list -- they are made once -- so what
	// goes is what they were wearing, not the cards.
	for (int row = 0; row < ROW_POOL; row++) {
		row_cover_url[row][0] = '\0';
		row_has_image[row] = false;
		row_art_failed[row] = false;
		cover_free(&row_images[row]);
		row_bound[row] = -1;
	}
}

static void art_drop_pictures(void) {
	for (int slot = 0; slot < QOBUZART_SLOTS; slot++) {
		art_release_slot(slot);
	}
	for (int row = 0; row < ROW_POOL; row++) {
		if (row_thumbs[row] && row_has_image[row]) {
			lv_image_set_src(row_thumbs[row], &icon_music2);
			lv_obj_add_style(row_thumbs[row], &theme_style_icon, 0);
			lv_obj_set_style_image_recolor_opa(row_thumbs[row], LV_OPA_COVER, 0);
			lv_obj_set_style_clip_corner(row_thumbs[row], false, 0);
			lv_obj_set_style_radius(row_thumbs[row], 0, 0);
		}
		row_has_image[row] = false;
		cover_free(&row_images[row]);
	}
}

#define ART_DROP_DELAY_MS 20000
static lv_timer_t *art_drop_timer;

static void art_drop_cb(lv_timer_t *timer) {
	lv_timer_pause(timer);
	art_drop_pictures();
	malloc_trim(0);
}

static void list_loaded_cb(lv_event_t *e) {
	(void)e;
	if (art_drop_timer) {
		lv_timer_pause(art_drop_timer);
	}
	if (!list_container) {
		return;
	}
	art_wake();
	lv_obj_update_layout(list_container);
	art_request_visible();
}

static void list_unloaded_cb(lv_event_t *e) {
	(void)e;
	if (art_drop_timer) {
		lv_timer_reset(art_drop_timer);
		lv_timer_resume(art_drop_timer);
	}
}

static bool song_list_kind(job_kind_t kind) {
	return kind == JOB_ALBUM_TRACKS || kind == JOB_PLAYLIST_TRACKS || kind == JOB_RANDOM ||
		   kind == JOB_FAV_SONGS || kind == JOB_SEARCH_SONGS || kind == JOB_GENRE_SONGS ||
		   kind == JOB_ALL_TRACKS;
}

static bool album_list_kind(job_kind_t kind) {
	return kind == JOB_ARTIST_ALBUMS || kind == JOB_NEWEST || kind == JOB_ALBUMS ||
		   kind == JOB_FAV_ALBUMS || kind == JOB_SEARCH_ALBUMS || kind == JOB_YEAR_ALBUMS ||
		   kind == JOB_FREQUENT;
}

static bool artist_list_kind(job_kind_t kind) {
	return kind == JOB_ARTISTS || kind == JOB_FAV_ARTISTS || kind == JOB_SEARCH_ARTISTS ||
		   kind == JOB_ALBUM_ARTISTS;
}

static bool playlist_list_kind(job_kind_t kind) { return kind == JOB_PLAYLISTS; }

// The three lists behind the one Favourites row, shown as tabs the way the
// search page groups its hits.
static bool favourite_list_kind(job_kind_t kind) {
	return kind == JOB_FAV_SONGS || kind == JOB_FAV_ALBUMS || kind == JOB_FAV_ARTISTS;
}


// The row the menu was opened on. The menu is modal, so one is enough; the
// identifiers are copied, not pointed at, so a list reload cannot change them.
static subsonic_song_t menu_song;
static subsonic_playlist_t menu_playlist;
static int menu_index = -1;
static job_kind_t menu_list_kind;
static bool menu_star_value;

// Choosing a playlist from a song's menu: the list on screen is the picker,
// and the song waits here until one is tapped.
static bool playlist_pick_mode;
static char pick_song_id[SUBSONIC_ID_MAX];
static job_t pick_return_job;
static bool pick_have_return;

static void reload_current_list(void) {
	if (!have_current_list) {
		return;
	}
	job_t job = current_list_job;
	job.offset = 0;
	run(&job, "loading");
}

static void do_download_song(void *user) {
	(void)user;
	if (!menu_song.id[0]) {
		return;
	}
	if (subsonicdl_exists(&menu_song)) {
		toast_success("already_downloaded");
		return;
	}
	if (!subsonicdl_start(&menu_song)) {
		gui_notify_popup("download_failed");
		return;
	}
	toast_success("download_started");
}

static void do_download_all_done(void *user) {
	(void)user;
	int queued = subsonicdl_enqueue(result_songs, result_count);
	if (queued > 0) {
		toast_success("download_started");
	} else {
		toast_success("already_downloaded");
	}
}

static void do_download_all(void *user) {
	(void)user;
	if (result_count <= 0 || !song_list_kind(list_kind)) {
		return;
	}
	char message[160];
	snprintf(message, sizeof(message), tr("download_all_note"), result_count);
	confirm_show("download_all", message, "download", do_download_all_done, NULL);
}

static void do_play_now(void *user) {
	(void)user;
	if (menu_index < 0 || menu_index >= result_count || !song_list_kind(list_kind)) {
		return;
	}
	job_t job = {0};
	job.kind = JOB_PLAY;
	job.index = menu_index;
	run(&job, NULL);
}

static void do_enqueue(void *user) {
	(void)user;
	if (menu_index < 0 || menu_index >= result_count || !song_list_kind(list_kind)) {
		return;
	}
	job_t job = {0};
	job.kind = JOB_ENQUEUE;
	job.index = menu_index;
	run(&job, "downloading");
}

static void do_star(void *user) {
	(void)user;
	job_t job = {0};
	job.kind = JOB_STAR;
	job.flag = menu_star_value;
	job.index = menu_index;

	// Every list that wears the row menu has to be named here. A list that is
	// left out falls through to the end and the tap silently does nothing,
	// which is how "add to favourites" came to do nothing at all on the lists
	// the newer sections open.
	switch (menu_list_kind) {
	case JOB_FAV_SONGS:
	case JOB_ALBUM_TRACKS:
	case JOB_PLAYLIST_TRACKS:
	case JOB_RANDOM:
	case JOB_SEARCH_SONGS:
	case JOB_GENRE_SONGS:
	case JOB_ALL_TRACKS:
		job.star_kind = SUBSONIC_STAR_SONG;
		snprintf(job.id_text, sizeof(job.id_text), "%s", menu_song.id);
		break;
	case JOB_FAV_ALBUMS:
	case JOB_ARTIST_ALBUMS:
	case JOB_NEWEST:
	case JOB_ALBUMS:
	case JOB_SEARCH_ALBUMS:
	case JOB_YEAR_ALBUMS:
	case JOB_FREQUENT:
		job.star_kind = SUBSONIC_STAR_ALBUM;
		snprintf(job.id_text, sizeof(job.id_text), "%s", result_albums[menu_index].id);
		break;
	case JOB_FAV_ARTISTS:
	case JOB_ARTISTS:
	case JOB_SEARCH_ARTISTS:
	case JOB_ALBUM_ARTISTS:
		job.star_kind = SUBSONIC_STAR_ARTIST;
		snprintf(job.id_text, sizeof(job.id_text), "%s", result_artists[menu_index].id);
		break;
	default:
		return;
	}

	run(&job, "loading");
}

static void do_lyrics(void *user) {
	(void)user;
	if (!menu_song.title[0]) {
		return;
	}
	job_t job = {0};
	job.kind = JOB_LYRICS;
	snprintf(job.text, sizeof(job.text), "%s", menu_song.artist);
	snprintf(job.text2, sizeof(job.text2), "%s", menu_song.title);
	run(&job, "loading");
}

static void do_artist_info(void *user) {
	(void)user;
	if (menu_index < 0 || menu_index >= result_count || !artist_list_kind(list_kind)) {
		return;
	}
	job_t job = {0};
	job.kind = JOB_ARTIST_INFO;
	snprintf(job.id_text, sizeof(job.id_text), "%s", result_artists[menu_index].id);
	snprintf(job.text, sizeof(job.text), "%s", result_artists[menu_index].name);
	run(&job, "loading");
}

static void do_add_to_playlist(void *user) {
	(void)user;
	if (!menu_song.id[0]) {
		return;
	}
	playlist_pick_mode = true;
	snprintf(pick_song_id, sizeof(pick_song_id), "%s", menu_song.id);
	pick_have_return = have_current_list;
	if (have_current_list) {
		pick_return_job = current_list_job;
	}
	job_t job = {0};
	job.kind = JOB_PLAYLISTS;
	run(&job, "loading");
}

static void do_remove_from_playlist(void *user) {
	(void)user;
	if (!have_current_list || current_list_job.kind != JOB_PLAYLIST_TRACKS || menu_index < 0) {
		return;
	}
	job_t job = {0};
	job.kind = JOB_PLAYLIST_REMOVE;
	snprintf(job.id_text, sizeof(job.id_text), "%s", current_list_job.id_text);
	job.index = menu_index;
	run(&job, "loading");
}

static void do_delete_playlist_confirmed(void *user) {
	(void)user;
	job_t job = {0};
	job.kind = JOB_DELETE_PLAYLIST;
	snprintf(job.id_text, sizeof(job.id_text), "%s", menu_playlist.id);
	run(&job, "loading");
}

static void do_delete_playlist(void *user) {
	(void)user;
	if (!menu_playlist.id[0]) {
		return;
	}
	char message[200];
	snprintf(message, sizeof(message), tr("delete_playlist_note"), menu_playlist.name);
	confirm_show("delete_playlist", message, "delete", do_delete_playlist_confirmed, NULL);
}

static void row_menu_cb(lv_event_t *e) {
	lv_event_stop_bubbling(e);
	if (switcher_back_drag_active() || player_sheet_drag_active()) {
		return;
	}
	int index = row_entry((int)(intptr_t)lv_event_get_user_data(e));
	if (index < 0 || index >= result_count) {
		return;
	}
	menu_index = index;
	menu_list_kind = list_kind;

	popover_item_t items[7];
	memset(items, 0, sizeof(items));
	int count = 0;

	if (song_list_kind(list_kind)) {
		menu_song = result_songs[index];

		// What the tap will do, taken from what the server says about this
		// very track rather than from which list it is standing in: a track
		// already starred is offered the un-starring, wherever it is shown.
		menu_star_value = !menu_song.starred;

		items[count].label = "play_now";
		items[count].action = do_play_now;
		count++;

		items[count].label = "add_to_queue";
		items[count].action = do_enqueue;
		count++;

		items[count].label = menu_star_value ? "medialist_add_to_favourites" : "remove_from_favourites";
		items[count].action = do_star;
		count++;

		items[count].label = "download";
		items[count].action = do_download_song;
		count++;

		items[count].label = "lyrics";
		items[count].action = do_lyrics;
		count++;

		items[count].label = "add_to_playlist";
		items[count].action = do_add_to_playlist;
		count++;

		if (list_kind == JOB_PLAYLIST_TRACKS) {
			items[count].label = "remove_from_playlist";
			items[count].action = do_remove_from_playlist;
		} else {
			items[count].label = "download_all";
			items[count].action = do_download_all;
		}
		count++;
	} else if (album_list_kind(list_kind)) {
		menu_star_value = !result_albums[menu_index].starred;
		items[count].label = menu_star_value ? "medialist_add_to_favourites" : "remove_from_favourites";
		items[count].action = do_star;
		count++;
	} else if (artist_list_kind(list_kind)) {
		menu_star_value = !result_artists[menu_index].starred;
		items[count].label = menu_star_value ? "medialist_add_to_favourites" : "remove_from_favourites";
		items[count].action = do_star;
		count++;

		items[count].label = "about_artist";
		items[count].action = do_artist_info;
		count++;
	} else if (playlist_list_kind(list_kind)) {
		menu_playlist = result_playlists[index];
		items[count].label = "delete_playlist";
		items[count].action = do_delete_playlist;
		count++;
	} else {
		return;
	}

	popover_show(lv_event_get_current_target(e), items, count);
}

// The badge a streamed track wears.
//
// The server says what the file is held in and how many kilobits a second it
// runs at, not the sample rate and the depth the system player's own index
// reads out of the file. So a lossless track is read as CD when its bitrate is
// the one a CD rip runs at and as hi-res when it is clearly more, and a track
// the server says nothing about wears no badge at all -- a wrong badge on
// every row is worse than none.
static const lv_image_dsc_t *quality_icon(const subsonic_song_t *t) {
	if (!t || !t->suffix[0]) {
		return NULL;
	}
	if (!strcasecmp(t->suffix, "dsd") || !strcasecmp(t->suffix, "dff") || !strcasecmp(t->suffix, "dsf")) {
		return &icon_quality_dsd;
	}
	if (!strcasecmp(t->suffix, "mp3") || !strcasecmp(t->suffix, "ogg") || !strcasecmp(t->suffix, "oga") ||
		!strcasecmp(t->suffix, "aac") || !strcasecmp(t->suffix, "m4a") || !strcasecmp(t->suffix, "opus") ||
		!strcasecmp(t->suffix, "wma")) {
		return &icon_quality_lossy;
	}
	if (!strcasecmp(t->suffix, "flac") || !strcasecmp(t->suffix, "wav") || !strcasecmp(t->suffix, "wv") ||
		!strcasecmp(t->suffix, "alac") || !strcasecmp(t->suffix, "ape") || !strcasecmp(t->suffix, "aiff")) {
		if (t->bitrate <= 0) {
			return NULL;
		}
		return t->bitrate > 1100 ? &icon_quality_hifi : &icon_quality_cd;
	}
	return NULL;
}

// ---------------------------------------------------------------------------
// The cards
//
// The pool is built once and every card in it is filled again as the scroll
// brings another entry under it. Which entry a card is showing is row_bound[];
// the callbacks take the card's place in the pool and look the entry up, so
// the same card can be a song one moment and an album the next.
// ---------------------------------------------------------------------------

typedef struct {
	lv_obj_t *row;
	lv_obj_t *thumb;
	lv_obj_t *title;
	lv_obj_t *detail; // the line under the title: the quality badge and the text
	lv_obj_t *badge;
	lv_obj_t *text;
	lv_obj_t *menu;
} pool_card_t;

static pool_card_t card[ROW_POOL];
static lv_obj_t *list_body;   // as tall as the list; the cards are placed on it
static lv_obj_t *list_new_row; // the one row that is not an entry: "new playlist"

// The quality badge and cover a card wears, by its place in the pool.
static void card_drop_art(int slot);

static void card_make(int slot) {
	pool_card_t *c = &card[slot];

	lv_obj_t *row = lv_btn_create(list_body);
	c->row = row;
	lv_obj_set_size(row, lv_pct(100), ROW_H);
	lv_obj_add_style(row, &theme_style_card, 0);
	lv_obj_add_style(row, &theme_style_card_pressed, LV_STATE_PRESSED);
	theme_card_shape(row, 12);
	lv_obj_set_style_shadow_width(row, 0, 0);
	lv_obj_set_style_pad_hor(row, 16, 0);
	lv_obj_set_style_pad_ver(row, 0, 0);
	lv_obj_set_style_pad_column(row, 8, 0);
	lv_obj_set_scrollable(row, false);
	lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_event_bubble(row, true);
	lv_obj_add_event_cb(row, row_clicked_cb, LV_EVENT_CLICKED, (void *)(intptr_t)slot);

	lv_obj_t *thumb = lv_image_create(row);
	c->thumb = thumb;
	row_thumbs[slot] = thumb;
	lv_obj_set_size(thumb, ROW_THUMB, ROW_THUMB);
	lv_image_set_inner_align(thumb, LV_IMAGE_ALIGN_CENTER);
	lv_image_set_src(thumb, &icon_music2);
	lv_obj_add_style(thumb, &theme_style_icon, 0);
	lv_obj_set_style_image_recolor_opa(thumb, LV_OPA_COVER, 0);
	lv_obj_set_event_bubble(thumb, true);

	lv_obj_t *texts = lv_obj_create(row);
	lv_obj_set_flex_grow(texts, 1);
	lv_obj_set_height(texts, LV_SIZE_CONTENT);
	lv_obj_set_style_bg_opa(texts, 0, 0);
	lv_obj_set_style_border_width(texts, 0, 0);
	lv_obj_set_style_pad_all(texts, 0, 0);
	lv_obj_set_style_pad_row(texts, 6, 0);
	lv_obj_set_scrollable(texts, false);
	lv_obj_set_event_bubble(texts, true);
	lv_obj_set_flex_flow(texts, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(texts, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);

	lv_obj_t *title = lv_label_create(texts);
	c->title = title;
	lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
	lv_obj_set_width(title, lv_pct(100));
	lv_obj_set_height(title, lv_font_get_line_height(&font_ui_24));
	lv_obj_add_style(title, &theme_style_text, 0);
	lv_obj_set_style_text_font(title, &font_ui_24, 0);

	lv_obj_t *detail = lv_obj_create(texts);
	c->detail = detail;
	lv_obj_set_width(detail, lv_pct(100));
	lv_obj_set_height(detail, LV_SIZE_CONTENT);
	lv_obj_set_style_bg_opa(detail, 0, 0);
	lv_obj_set_style_border_width(detail, 0, 0);
	lv_obj_set_style_radius(detail, 0, 0);
	lv_obj_set_style_pad_all(detail, 0, 0);
	lv_obj_set_style_pad_column(detail, 8, 0);
	lv_obj_set_scrollable(detail, false);
	lv_obj_set_event_bubble(detail, true);
	lv_obj_set_flex_flow(detail, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(detail, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

	lv_obj_t *badge = lv_image_create(detail);
	c->badge = badge;
	lv_obj_add_style(badge, &theme_style_icon, 0);
	// The badge keeps its own colours: gold for hi-res and green for CD are
	// the whole point of it.
	lv_obj_set_style_image_recolor_opa(badge, LV_OPA_TRANSP, 0);
	lv_obj_set_event_bubble(badge, true);

	lv_obj_t *text = lv_label_create(detail);
	c->text = text;
	lv_label_set_long_mode(text, LV_LABEL_LONG_DOT);
	lv_obj_set_flex_grow(text, 1);
	lv_obj_set_height(text, lv_font_get_line_height(&font_ui_20));
	lv_obj_add_style(text, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(text, &font_ui_20, 0);

	lv_obj_t *menu_btn = lv_btn_create(row);
	c->menu = menu_btn;
	lv_obj_set_size(menu_btn, 44, 44);
	lv_obj_set_style_bg_opa(menu_btn, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(menu_btn, 0, 0);
	lv_obj_set_style_shadow_width(menu_btn, 0, 0);
	lv_obj_set_style_pad_all(menu_btn, 0, 0);
	lv_obj_add_event_cb(menu_btn, row_menu_cb, LV_EVENT_CLICKED, (void *)(intptr_t)slot);

	lv_obj_t *dots = lv_image_create(menu_btn);
	lv_image_set_src(dots, &icon_ellipsis_vertical);
	lv_obj_add_style(dots, &theme_style_icon, 0);
	lv_obj_set_style_image_recolor_opa(dots, LV_OPA_COVER, 0);
	lv_obj_center(dots);

	row_bound[slot] = -1;
}

static void new_row_clicked_cb(lv_event_t *e) {
	if (switcher_back_drag_active() || player_sheet_drag_active()) {
		return;
	}
	open_new_playlist_cb(e);
}

// The entry behind a card's place in the pool, or -1 when it is showing
// nothing. The callbacks ask this rather than trusting a number baked into
// the card when it was made.
static int row_entry(int slot) { return (slot >= 0 && slot < ROW_POOL) ? row_bound[slot] : -1; }

// Puts one entry into one card: its name, its line under the name, its badge
// and its cover. The card is reused, so everything in it is set again and
// whatever it wore before is dropped first.
static void card_fill(int slot, int index) {
	pool_card_t *c = &card[slot];
	row_bound[slot] = index;

	char detail[400];
	detail[0] = '\0';
	const char *name = "";
	const char *cover = NULL;
	const lv_image_dsc_t *quality = NULL;
	bool menu = false;

	switch (result_kind) {
	case JOB_ALBUM_TRACKS:
	case JOB_PLAYLIST_TRACKS:
	case JOB_RANDOM:
	case JOB_FAV_SONGS:
	case JOB_SEARCH_SONGS:
	case JOB_GENRE_SONGS:
	case JOB_ALL_TRACKS: {
		const subsonic_song_t *t = &result_songs[index];
		name = t->title;
		char length[16];
		duration_text(t->duration, length, sizeof(length));
		snprintf(detail, sizeof(detail), "%s%s%s", t->artist, length[0] ? " \xC2\xB7 " : "", length);
		static char url[QOBUZART_URL_MAX];
		if (subsonic_cover_url(t->cover_id, ROW_THUMB * 2, url, sizeof(url))) {
			cover = url;
		}
		quality = quality_icon(t);
		menu = true;
		break;
	}
	case JOB_ARTIST_ALBUMS:
	case JOB_NEWEST:
	case JOB_ALBUMS:
	case JOB_FAV_ALBUMS:
	case JOB_SEARCH_ALBUMS:
	case JOB_YEAR_ALBUMS:
	case JOB_FREQUENT: {
		const subsonic_album_t *a = &result_albums[index];
		name = a->title;
		if (a->year > 0) {
			snprintf(detail, sizeof(detail), "%s \xC2\xB7 %d", a->artist, a->year);
		} else {
			snprintf(detail, sizeof(detail), "%s", a->artist);
		}
		static char url[QOBUZART_URL_MAX];
		if (subsonic_cover_url(a->cover_id, ROW_THUMB * 2, url, sizeof(url))) {
			cover = url;
		}
		menu = true;
		break;
	}
	case JOB_ARTISTS:
	case JOB_FAV_ARTISTS:
	case JOB_SEARCH_ARTISTS:
	case JOB_ALBUM_ARTISTS: {
		const subsonic_artist_t *a = &result_artists[index];
		name = a->name;
		char count[48];
		snprintf(count, sizeof(count), count_text(a->album_count, "%d albums", "%d album"), a->album_count);
		snprintf(detail, sizeof(detail), "%s", a->album_count > 0 ? count : "");
		static char url[QOBUZART_URL_MAX];
		if (subsonic_cover_url(a->cover_id, ROW_THUMB * 2, url, sizeof(url))) {
			cover = url;
		}
		menu = true;
		break;
	}
	case JOB_YEARS: {
		const subsonic_year_t *y = &result_years[index];
		static char label[16];
		snprintf(label, sizeof(label), "%d", y->year);
		name = label;
		snprintf(detail, sizeof(detail), count_text(y->album_count, "%d albums", "%d album"), y->album_count);
		break;
	}
	case JOB_GENRES: {
		const subsonic_genre_t *g = &result_genres[index];
		name = g->name;
		snprintf(detail, sizeof(detail), count_text(g->song_count, "%d songs", "%d song"), g->song_count);
		break;
	}
	case JOB_PLAYLISTS: {
		const subsonic_playlist_t *pl = &result_playlists[index];
		name = pl->name;
		snprintf(detail, sizeof(detail), count_text(pl->song_count, "%d songs", "%d song"), pl->song_count);
		static char url[QOBUZART_URL_MAX];
		if (subsonic_cover_url(pl->cover_id, ROW_THUMB * 2, url, sizeof(url))) {
			cover = url;
		}
		menu = true;
		break;
	}
	default:
		break;
	}

	lv_label_set_text(c->title, name);
	if (detail[0]) {
		lv_label_set_text(c->text, detail);
		lv_obj_set_hidden(c->detail, false);
	} else if (!quality) {
		lv_obj_set_hidden(c->detail, true);
	} else {
		lv_label_set_text(c->text, "");
		lv_obj_set_hidden(c->detail, false);
	}
	lv_image_set_src(c->badge, quality ? quality : &icon_music2);
	lv_obj_set_hidden(c->badge, !quality);
	lv_obj_set_hidden(c->menu, !menu);

	// The picture last, and only after what was on the card before is gone:
	// a card showing a new entry must not keep the old one's cover.
	card_drop_art(slot);
	if (cover && cover[0]) {
		snprintf(row_cover_url[slot], sizeof(row_cover_url[0]), "%s", cover);
	}
	lv_image_set_src(c->thumb, &icon_music2);
	lv_obj_add_style(c->thumb, &theme_style_icon, 0);
	lv_obj_set_style_image_recolor_opa(c->thumb, LV_OPA_COVER, 0);
	lv_obj_set_style_clip_corner(c->thumb, false, 0);
	lv_obj_set_style_radius(c->thumb, 0, 0);
}

static void card_drop_art(int slot) {
	for (int s = 0; s < QOBUZART_SLOTS; s++) {
		if (slot_owner[s] == slot) {
			art_release_slot(s);
		}
	}
	row_cover_url[slot][0] = '\0';
	row_has_image[slot] = false;
	row_art_failed[slot] = false;
	cover_free(&row_images[slot]);
}

// Brings the cards under the entries the reader can see, and no others. Runs
// on every scroll and after every page that arrives.
static void rows_window_update(void) {
	if (!list_body) {
		return;
	}
	int count = result_count;
	if (count <= 0) {
		for (int s = 0; s < ROW_POOL; s++) {
			row_bound[s] = -1;
			lv_obj_set_hidden(card[s].row, true);
		}
		return;
	}

	// The row that makes a playlist takes the first place when it is up, and
	// the entries are drawn under it.
	int head = (list_new_row && !lv_obj_is_hidden(list_new_row)) ? 1 : 0;
	int32_t view_top = lv_obj_get_scroll_y(list_container);
	int32_t view_h = lv_obj_get_height(list_container);
	if (view_h <= 0) {
		// Before the page has been laid out it has no height yet, and a
		// window of no height is two rows on a screen that holds eight.
		lv_obj_update_layout(list_container);
		view_h = lv_obj_get_height(list_container);
	}
	if (view_h <= 0) {
		view_h = 600;
	}
	int first = (int)((view_top - ROW_PITCH) / ROW_PITCH) - head;
	if (first < 0) {
		first = 0;
	}
	int last = (int)((view_top + view_h + ROW_PITCH) / ROW_PITCH) + 1 - head;
	if (last > count) {
		last = count;
	}
	if (last - first > ROW_POOL) {
		last = first + ROW_POOL;
	}

	for (int i = first; i < last; i++) {
		int slot = i % ROW_POOL;
		if (row_bound[slot] != i) {
			card_fill(slot, i);
		}
		lv_obj_set_pos(card[slot].row, 0, (i + head) * ROW_PITCH);
		lv_obj_set_hidden(card[slot].row, false);
	}
	for (int s = 0; s < ROW_POOL; s++) {
		if (row_bound[s] < first || row_bound[s] >= last) {
			row_bound[s] = -1;
			lv_obj_set_hidden(card[s].row, true);
		}
	}
}

static void fill_list(int from) {
	if (from == 0) {
		art_forget_rows();
		for (int s = 0; s < ROW_POOL; s++) {
			row_bound[s] = -1;
		}
	}
	list_kind = result_kind;

	// The line that makes a playlist, above the list of them. It is not an
	// entry and holds no place in the pool: it is made once and shown when
	// this is the list of playlists.
	bool want_new = result_kind == JOB_PLAYLISTS && !playlist_pick_mode;
	lv_obj_set_hidden(list_new_row, !want_new);
	lv_obj_set_pos(list_new_row, 0, 0);
	lv_obj_set_height(list_body, (result_count + (want_new ? 1 : 0)) * ROW_PITCH - 8);

	list_tabs_update();
	// The play button is for the lists whose rows are the tracks it would
	// deal: an album list has to ask the server for each record's first.
	bool want_play = song_list_kind(result_kind) && !playlist_pick_mode;
	// The order button is for the list the server has more than one order
	// for: its albums. Everything else comes back the way the server keeps it.
	bool want_sort = result_kind == JOB_ALBUMS;
	lv_obj_set_hidden(list_play_btn, !want_play);
	lv_obj_set_hidden(list_sort_btn, !want_sort);

	// The buttons are packed against the corner: one hidden must not leave a
	// hole the heading still has to clear. The search is always at the
	// corner, then whichever of the others this list wears.
	int slots = 1;
	if (want_sort) {
		corner_place(list_sort_btn, list_cfg, slots++);
	}
	if (want_play) {
		corner_place(list_play_btn, list_cfg, slots++);
	}

	lv_obj_set_hidden(list_empty, result_count != 0);
	lv_label_set_text(list_title, result_title);
	// The heading was measured for "Subsonic" and the corner of a home page;
	// this list has its own name and its own buttons, and a heading that ends
	// in an ellipsis tells the reader nothing.
	settingsrow_title_corner_slots(list_title, list_cfg, slots);

	rows_window_update();
}

// ---------------------------------------------------------------------------
// what comes back from the worker, on the GUI thread
// ---------------------------------------------------------------------------

static void job_done_cb(void *user) {
	(void)user;
	busy_hide();

	if (result_error[0]) {
		gui_notify_popup(result_error);
		page_loading = false;
		return;
	}

	switch (done_kind) {
	case JOB_LOGIN:
		rebuild_home();
		switch_screen(subsonic_screen);
		toast_success("signed_in");
		break;

	case JOB_PLAY:
	case JOB_ENQUEUE:
		break;

	case JOB_STAR:
		toast_success(done_star_removed ? "favourite_removed" : "added_to_favourites");
		// The row keeps the account's new answer, so the menu offers the other
		// thing the next time it is opened rather than repeating the tap.
		if (done_star_index >= 0 && done_star_index < result_count) {
			bool now = !done_star_removed;
			if (done_star_kind == SUBSONIC_STAR_SONG) {
				result_songs[done_star_index].starred = now;
			} else if (done_star_kind == SUBSONIC_STAR_ALBUM) {
				result_albums[done_star_index].starred = now;
			} else {
				result_artists[done_star_index].starred = now;
			}
		}
		if (done_star_removed && have_current_list && favourite_list_kind(current_list_job.kind)) {
			reload_current_list();
		}
		break;

	case JOB_ARTIST_INFO:
		if (!result_text_full[0]) {
			gui_notify_popup(tr("no_biography"));
		} else {
			show_text_page(result_title, result_text_full);
		}
		break;

	case JOB_LYRICS:
		if (!result_text_full[0]) {
			gui_notify_popup(tr("no_lyrics"));
		} else {
			show_text_page(result_title, result_text_full);
		}
		break;

	case JOB_CREATE_PLAYLIST:
		toast_success("playlist_created");
		{
			job_t job = {0};
			job.kind = JOB_PLAYLISTS;
			run(&job, "loading");
		}
		break;

	case JOB_DELETE_PLAYLIST:
		toast_success("playlist_deleted");
		{
			job_t job = {0};
			job.kind = JOB_PLAYLISTS;
			run(&job, "loading");
		}
		break;

	case JOB_PLAYLIST_ADD:
		toast_success("added_to_playlist");
		playlist_pick_mode = false;
		if (pick_have_return) {
			job_t back = pick_return_job;
			back.offset = 0;
			run(&back, "loading");
		} else {
			reload_current_list();
		}
		break;

	case JOB_PLAYLIST_REMOVE:
		toast_success("removed_from_playlist");
		reload_current_list();
		break;

	default:
		fill_list(result_from);
		page_loading = false;
		page_more = (result_count - result_from == SUBSONIC_PAGE_LIMIT) && result_count < SUBSONIC_MAX_HELD;
		if (lv_screen_active() != list_screen && result_from == 0) {
			switch_screen(list_screen);
		}
		break;
	}
}

// ---------------------------------------------------------------------------
// playback
// ---------------------------------------------------------------------------

#define PREFETCH_AHEAD 2

static void slow_start_async(void *user) {
	int seconds = (int)(intptr_t)user;
	char message[128];
	snprintf(message, sizeof(message), tr("stream_slow_connection"), seconds);
	gui_notify_popup(message);
}

static void on_slow_start(int seconds) { gui_post(slow_start_async, (void *)(intptr_t)seconds); }

static bool waiting_for_track;
static bool track_is_playable(const char *path);
static void prefetch_urgent(const char *wanted_path);

static void resume_if_waiting_async(void *user) {
	(void)user;
	if (!waiting_for_track) {
		return;
	}
	if (wifitransfer_get_enabled()) {
		return;
	}
	int index = playlist_current_index();
	char path[512];
	if (index < 0 || !playlist_path_at(index, path, sizeof(path))) {
		return;
	}
	if (subsoniccache_owns(path) && !track_is_playable(path)) {
		return;
	}
	waiting_for_track = false;
	device_state_play_queue_index(index);
	player_refresh_now_playing();
}

static bool track_is_playable(const char *path) {
	subsonic_key_t key = subsoniccache_key_from_path(path);
	if (subsoniccache_find(key, NULL, 0)) {
		return true;
	}
	bool growing = growfile_is_growing(path);
	bool downloading = key != 0 && subsoniccache_downloading_key() == key;
	return growing || downloading;
}

static void downloading_note_async(void *user) {
	(void)user;
	gui_notify_popup("downloading");
}

static bool subsonic_prepare_track(const char *path) {
	if (!subsoniccache_owns(path)) {
		waiting_for_track = false;
		return true;
	}
	if (track_is_playable(path)) {
		waiting_for_track = false;
		return true;
	}
	subsoniccache_set_network_wanted(true);
	waiting_for_track = true;
	device_state_stop();
	prefetch_urgent(path);
	gui_post(downloading_note_async, NULL);
	return false;
}

static void play_started_async(void *user) {
	(void)user;
	player_refresh_now_playing();
	switch_screen(player_screen);
}

// Builds the stream URL and starts the cache download. Worker thread only.
static bool prepare_song(const subsonic_song_t *song, char *out, size_t size) {
	subsonic_key_t key = subsoniccache_key(song->id);
	char url[SUBSONIC_URL_MAX];
	if (!subsonic_stream_url(song, url, sizeof(url))) {
		return false;
	}
	return subsoniccache_start(key, song->suffix, url, song->duration, out, size);
}

// Adding to the queue needs the file in the cache first, but the queue itself
// belongs to the GUI thread. The worker downloads and sidecars, then hands the
// path over; the actual playlist_enqueue() runs there.
static void enqueue_ready_async(void *user) {
	char *path = user;
	bool ok = playlist_enqueue(path);
	free(path);
	if (ok) {
		toast_success("added_to_queue");
	} else {
		gui_notify_popup(tr("out_of_memory"));
	}
}

// Worker thread only.
static void enqueue_track(int index) {
	if (index < 0 || index >= result_count) {
		return;
	}
	const subsonic_song_t *song = &result_songs[index];
	char path[512];
	if (!prepare_song(song, path, sizeof(path))) {
		const char *why = subsoniccache_last_error();
		snprintf(result_error, sizeof(result_error), "%s", why && why[0] ? why : tr("download_failed"));
		return;
	}
	subsoniccache_write_sidecars(subsoniccache_key(song->id), song->suffix, song->title, song->artist, song->album,
								 song->album_id, song->track, NULL, song->id, song->starred);
	char *copy = strdup(path);
	if (!copy) {
		snprintf(result_error, sizeof(result_error), "%s", tr("out_of_memory"));
		return;
	}
	gui_post(enqueue_ready_async, copy);
}

// ---------------------------------------------------------------------------
// prefetching on its own thread
// ---------------------------------------------------------------------------

static pthread_mutex_t prefetch_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t prefetch_ready = PTHREAD_COND_INITIALIZER;

static subsonic_key_t prefetch_want_key;
static bool prefetch_started;

static subsonic_key_t prefetch_failed_key;
static uint32_t prefetch_failed_ms;
#define PREFETCH_RETRY_MS 4000

static subsonic_song_t queued_songs[SUBSONIC_MAX_HELD];
static int queued_count;

static void *prefetch_main(void *arg);

static void prefetch_submit(int index) {
	(void)index;
	pthread_mutex_lock(&prefetch_lock);
	if (!prefetch_started) {
		pthread_t thread;
		if (pthread_create(&thread, NULL, prefetch_main, NULL) == 0) {
			pthread_detach(thread);
			prefetch_started = true;
		}
	}
	pthread_cond_broadcast(&prefetch_ready);
	pthread_mutex_unlock(&prefetch_lock);
}

static int queued_index_of(subsonic_key_t key) {
	for (int i = 0; i < queued_count; i++) {
		if (subsoniccache_key(queued_songs[i].id) == key) {
			return i;
		}
	}
	return -1;
}

static void prefetch_urgent(const char *wanted_path) {
	subsonic_key_t key = subsoniccache_key_from_path(wanted_path);
	if (key == 0) {
		return;
	}
	pthread_mutex_lock(&prefetch_lock);
	prefetch_want_key = key;
	pthread_cond_broadcast(&prefetch_ready);
	pthread_mutex_unlock(&prefetch_lock);
}

static void *prefetch_main(void *arg) {
	(void)arg;
	thread_be_background("subsonic prefetch");

	for (;;) {
		pthread_mutex_lock(&prefetch_lock);
		while (prefetch_want_key == 0) {
			pthread_cond_wait(&prefetch_ready, &prefetch_lock);
		}
		subsonic_key_t key = prefetch_want_key;
		pthread_mutex_unlock(&prefetch_lock);

		if (key == prefetch_failed_key && lv_tick_get() - prefetch_failed_ms < PREFETCH_RETRY_MS) {
			usleep(300 * 1000);
			continue;
		}

		int index = queued_index_of(key);
		if (index < 0) {
			prefetch_failed_key = key;
			prefetch_failed_ms = lv_tick_get();
			pthread_mutex_lock(&prefetch_lock);
			if (prefetch_want_key == key) {
				prefetch_want_key = 0;
			}
			pthread_mutex_unlock(&prefetch_lock);
			continue;
		}

		subsonic_song_t song = queued_songs[index];
		subsoniccache_wait_idle();

		pthread_mutex_lock(&prefetch_lock);
		bool moved_on = prefetch_want_key != key;
		pthread_mutex_unlock(&prefetch_lock);
		if (moved_on) {
			continue;
		}

		char path[512];
		bool ok = prepare_song(&song, path, sizeof(path));
		if (ok) {
			subsoniccache_note_played(path);
			if (prefetch_failed_key == key) {
				prefetch_failed_key = 0;
			}
		} else {
			fprintf(stderr, "subsonic: %016llx does not download: %s\n", key, subsoniccache_last_error());
			prefetch_failed_key = key;
			prefetch_failed_ms = lv_tick_get();
		}

		// However it went, this request has been served: the watchdog recomputes
		// on its next pass.
		pthread_mutex_lock(&prefetch_lock);
		if (prefetch_want_key == key) {
			prefetch_want_key = 0;
		}
		bool superseded = prefetch_want_key != 0 && prefetch_want_key != key;
		pthread_mutex_unlock(&prefetch_lock);

		if (ok && superseded && subsoniccache_downloading_key() == key) {
			fprintf(stderr, "subsonic: %016llx had started but is no longer needed, dropping it\n", key);
			subsoniccache_abandon_all();
		}

		if (ok && !superseded) {
			gui_post(resume_if_waiting_async, NULL);
		}
	}
	return NULL;
}

// The queue watchdog, once a second on the GUI thread.
static void queue_watch_cb(lv_timer_t *timer) {
	(void)timer;

	bool library_queue = playlist_is_library_backed();
	if (library_queue) {
		subsoniccache_set_protected(NULL, 0);
		waiting_for_track = false;
	}

	bool transfer_on = wifitransfer_get_enabled();
	if (transfer_on) {
		waiting_for_track = false;
	}

	int count = playlist_count();
	int current = playlist_current_index();

	static char queued[SUBSONICCACHE_PROTECTED_MAX][512];
	static const char *queued_ptr[SUBSONICCACHE_PROTECTED_MAX];
	int protect = 0;
	for (int i = current; !library_queue && i >= 0 && i < count && protect < SUBSONICCACHE_PROTECTED_MAX; i++) {
		if (playlist_path_at(i, queued[protect], sizeof(queued[0]))) {
			queued_ptr[protect] = queued[protect];
			protect++;
		}
	}
	if (!library_queue) {
		subsoniccache_set_protected(queued_ptr, protect);
	}

	subsonic_key_t want_key = 0;
	if (!library_queue && !transfer_on && current >= 0 && queued_count > 0) {
		for (int i = current; i <= current + PREFETCH_AHEAD && i < count && want_key == 0; i++) {
			char path[512];
			if (!playlist_path_at(i, path, sizeof(path)) || !subsoniccache_owns(path)) {
				continue;
			}
			subsonic_key_t key = subsoniccache_key_from_path(path);
			if (key != 0 && !subsoniccache_find(key, NULL, 0)) {
				want_key = key;
			}
		}
	}

	pthread_mutex_lock(&prefetch_lock);
	if (want_key != prefetch_want_key) {
		prefetch_want_key = want_key;
		pthread_cond_broadcast(&prefetch_ready);
	}
	pthread_mutex_unlock(&prefetch_lock);

	if (waiting_for_track) {
		int index = playlist_current_index();
		char wanted[512];
		if (index >= 0 && playlist_path_at(index, wanted, sizeof(wanted)) && !subsoniccache_owns(wanted)) {
			waiting_for_track = false;
		}
	}

	subsoniccache_set_network_wanted(want_key != 0 || waiting_for_track);
}

// `shuffled` puts the queue in a random order rather than in the list's own:
// the same tracks, dealt differently. `index` still names the one to start on.
static void do_play(int index, bool shuffled) {
	if (index < 0 || index >= result_count) {
		return;
	}

	const subsonic_song_t *song = &result_songs[index];

	streamturn_abandon_all();

	char path[512];
	if (!prepare_song(song, path, sizeof(path))) {
		const char *why = subsoniccache_last_error();
		snprintf(result_error, sizeof(result_error), "%s", why && why[0] ? why : tr("download_failed"));
		return;
	}

	subsoniccache_note_played(path);

	char cover[QOBUZART_URL_MAX];
	cover[0] = '\0';
	subsonic_cover_url(song->cover_id, 0, cover, sizeof(cover));

	subsoniccache_write_sidecars(subsoniccache_key(song->id), song->suffix, song->title, song->artist, song->album,
								 song->album_id, song->track, NULL, song->id, song->starred);

	static char paths[SUBSONIC_MAX_HELD][512];
	static const char *path_ptr[SUBSONIC_MAX_HELD];

	// The order the queue is dealt in: the list as it stands, or a shuffle of
	// it. Which slot the starting track lands in is what `start` records.
	int order[SUBSONIC_MAX_HELD];
	int order_n = 0;
	for (int i = 0; i < result_count && order_n < SUBSONIC_MAX_HELD; i++) {
		order[order_n++] = i;
	}
	if (shuffled) {
		for (int i = order_n - 1; i > 0; i--) {
			int j = rand() % (i + 1);
			int t = order[i];
			order[i] = order[j];
			order[j] = t;
		}
	}

	queued_count = 0;
	int start = 0;
	for (int k = 0; k < order_n && queued_count < SUBSONIC_MAX_HELD; k++) {
		int i = order[k];
		if (i == index) {
			start = queued_count;
			snprintf(paths[queued_count], sizeof(paths[0]), "%s", path);
		} else {
			subsoniccache_path(subsoniccache_key(result_songs[i].id), result_songs[i].suffix, paths[queued_count],
							   sizeof(paths[0]));
		}
		path_ptr[queued_count] = paths[queued_count];
		queued_songs[queued_count] = result_songs[i];
		queued_count++;
	}

	if (queued_count == 0) {
		return;
	}

	for (int i = 0; i < queued_count; i++) {
		if (i == start) {
			continue;
		}
		const subsonic_song_t *t = &queued_songs[i];
		subsoniccache_write_sidecars(subsoniccache_key(t->id), t->suffix, t->title, t->artist, t->album, t->album_id,
									 t->track, NULL, t->id, t->starred);
	}

	device_state_play_list(path_ptr, queued_count, start);

	subsoniccache_write_sidecars(subsoniccache_key(song->id), song->suffix, song->title, song->artist, song->album,
								 song->album_id, song->track, cover, song->id, song->starred);

	gui_post(play_started_async, NULL);
	prefetch_submit(start);
}

// ---------------------------------------------------------------------------
// the worker
// ---------------------------------------------------------------------------

static bool job_pages(job_kind_t kind) {
	switch (kind) {
	case JOB_ARTISTS:
	case JOB_ARTIST_ALBUMS:
	case JOB_ALBUM_TRACKS:
	case JOB_NEWEST:
	case JOB_PLAYLIST_TRACKS:
	case JOB_ALBUMS:
	case JOB_FAV_SONGS:
	case JOB_FAV_ALBUMS:
	case JOB_FAV_ARTISTS:
	case JOB_SEARCH_SONGS:
	case JOB_SEARCH_ALBUMS:
	case JOB_SEARCH_ARTISTS:
	case JOB_GENRE_SONGS:
	case JOB_ALL_TRACKS:
	case JOB_ALBUM_ARTISTS:
	case JOB_YEAR_ALBUMS:
	case JOB_FREQUENT:
		return true;
	default:
		return false;
	}
}

static bool job_is_list(job_kind_t kind) {
	return job_pages(kind) || kind == JOB_PLAYLISTS || kind == JOB_RANDOM || kind == JOB_GENRES ||
		   kind == JOB_YEARS;
}

static void *worker_main(void *arg) {
	(void)arg;

	for (;;) {
		pthread_mutex_lock(&job_lock);
		while (!have_pending) {
			pthread_cond_wait(&job_ready, &job_lock);
		}
		job_t job = pending;
		have_pending = false;
		unsigned serial = job_serial;
		pthread_mutex_unlock(&job_lock);

		result_error[0] = '\0';
		int off = job.offset;
		int want = SUBSONIC_PAGE_LIMIT;
		int n = 0;

		switch (job.kind) {
		case JOB_LOGIN:
			if (!subsonic_login(job.url, job.text, job.text2)) {
				snprintf(result_error, sizeof(result_error), "%s", subsonic_last_error());
			}
			break;

		case JOB_ARTISTS:
			n = subsonic_get_artists(off, result_artists + off, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("artists"));
			break;

		case JOB_ARTIST_ALBUMS:
			n = subsonic_get_artist_albums(job.id_text, off, result_albums + off, want);
			snprintf(result_title, sizeof(result_title), "%.150s", job.text);
			break;

		case JOB_ALBUM_TRACKS: {
			subsonic_album_t album;
			n = subsonic_get_album(job.id_text, &album, result_songs + off, off, want);
			snprintf(result_title, sizeof(result_title), "%.150s", job.text);
			break;
		}

		case JOB_NEWEST:
			n = subsonic_get_newest_albums(off, result_albums + off, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("recently_added"));
			break;

		case JOB_PLAYLISTS:
			n = subsonic_get_playlists(result_playlists, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("playlists"));
			break;

		case JOB_PLAYLIST_TRACKS:
			n = subsonic_get_playlist_songs(job.id_text, result_songs + off, off, want);
			snprintf(result_title, sizeof(result_title), "%.150s", job.text);
			break;

		case JOB_RANDOM:
			n = subsonic_get_random_songs(result_songs, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("random_songs"));
			break;

		case JOB_ALBUMS:
			n = subsonic_get_albums_ordered(albums_order, off, result_albums + off, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("albums"));
			break;

		case JOB_FAV_SONGS:
			n = subsonic_get_starred_songs(off, result_songs + off, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("favourites"));
			break;

		case JOB_FAV_ALBUMS:
			n = subsonic_get_starred_albums(off, result_albums + off, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("favourites"));
			break;

		case JOB_FAV_ARTISTS:
			n = subsonic_get_starred_artists(off, result_artists + off, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("favourites"));
			break;

		case JOB_SEARCH_SONGS:
			n = subsonic_search_songs(job.text, off, result_songs + off, want);
			snprintf(result_title, sizeof(result_title), "%.150s", job.text);
			break;

		case JOB_SEARCH_ALBUMS:
			n = subsonic_search_albums(job.text, off, result_albums + off, want);
			snprintf(result_title, sizeof(result_title), "%.150s", job.text);
			break;

		case JOB_SEARCH_ARTISTS:
			n = subsonic_search_artists(job.text, off, result_artists + off, want);
			snprintf(result_title, sizeof(result_title), "%.150s", job.text);
			break;

		case JOB_GENRES:
			n = subsonic_get_genres(result_genres, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("genres"));
			break;

		case JOB_GENRE_SONGS:
			n = subsonic_get_songs_by_genre(job.text, off, result_songs + off, want);
			snprintf(result_title, sizeof(result_title), "%.150s", job.text);
			break;

		case JOB_ALL_TRACKS:
			n = subsonic_get_all_songs(off, result_songs + off, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("music_all_tracks"));
			break;

		case JOB_ALBUM_ARTISTS:
			n = subsonic_get_album_artists(off, result_artists + off, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("music_album_artists"));
			break;

		// The years come as one list rather than page by page: there are a
		// dozen of them, and the walking is done once in the client.
		case JOB_YEARS:
			n = subsonic_get_years(result_years, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("music_year"));
			break;

		case JOB_YEAR_ALBUMS:
			n = subsonic_get_albums_by_year(job.index, off, result_albums + off, want);
			snprintf(result_title, sizeof(result_title), "%.150s", job.text);
			break;

		case JOB_FREQUENT:
			n = subsonic_get_frequent_albums(off, result_albums + off, want);
			snprintf(result_title, sizeof(result_title), "%s", tr("music_most_played"));
			break;

		case JOB_ARTIST_INFO:
			result_text_full[0] = '\0';
			if (!subsonic_get_artist_info(job.id_text, result_text_full, sizeof(result_text_full))) {
				const char *why = subsonic_last_error();
				if (why && why[0]) {
					snprintf(result_error, sizeof(result_error), "%s", why);
				}
			}
			snprintf(result_title, sizeof(result_title), "%.150s", job.text);
			break;

		case JOB_LYRICS:
			result_text_full[0] = '\0';
			if (!subsonic_get_lyrics(job.text, job.text2, result_text_full, sizeof(result_text_full))) {
				const char *why = subsonic_last_error();
				if (why && why[0]) {
					snprintf(result_error, sizeof(result_error), "%s", why);
				}
			}
			snprintf(result_title, sizeof(result_title), "%.150s", job.text2);
			break;

		case JOB_CREATE_PLAYLIST: {
			char new_id[SUBSONIC_ID_MAX];
			if (!subsonic_create_playlist(job.text, new_id, sizeof(new_id))) {
				snprintf(result_error, sizeof(result_error), "%s", subsonic_last_error());
			}
			break;
		}

		case JOB_DELETE_PLAYLIST:
			if (!subsonic_delete_playlist(job.id_text)) {
				snprintf(result_error, sizeof(result_error), "%s", subsonic_last_error());
			}
			break;

		case JOB_PLAYLIST_ADD:
			if (!subsonic_playlist_add_song(job.id_text, job.text)) {
				snprintf(result_error, sizeof(result_error), "%s", subsonic_last_error());
			}
			break;

		case JOB_PLAYLIST_REMOVE:
			if (!subsonic_playlist_remove_song(job.id_text, job.index)) {
				snprintf(result_error, sizeof(result_error), "%s", subsonic_last_error());
			}
			break;

		case JOB_PLAY:
			do_play(job.index, job.flag);
			break;

		case JOB_ENQUEUE:
			enqueue_track(job.index);
			break;

		case JOB_STAR:
			if (!subsonic_set_star((subsonic_star_kind_t)job.star_kind, job.id_text, job.flag)) {
				snprintf(result_error, sizeof(result_error), "%s", subsonic_last_error());
			}
			break;

		default:
			break;
		}

		if (n < 0) {
			snprintf(result_error, sizeof(result_error), "%s", subsonic_last_error());
			n = 0;
		}

		// A late answer to a request that no longer matters is dropped.
		if (serial != job_serial) {
			continue;
		}

		if (job_is_list(job.kind)) {
			result_kind = job.kind;
			result_from = off;
			result_count = off + n;
		}

		done_kind = job.kind;
		done_star_removed = job.kind == JOB_STAR && !job.flag;
		done_star_index = job.index;
		done_star_kind = (subsonic_star_kind_t)job.star_kind;
		gui_post(job_done_cb, NULL);
	}
	return NULL;
}

static void start_worker(void) {
	if (worker_started) {
		return;
	}
	pthread_t thread;
	if (pthread_create(&thread, NULL, worker_main, NULL) == 0) {
		pthread_detach(thread);
		worker_started = true;
	}
}

// ---------------------------------------------------------------------------
// history
// ---------------------------------------------------------------------------

#define LIST_HISTORY_DEPTH 8
static job_t list_history[LIST_HISTORY_DEPTH];
static int list_history_len;

static bool list_back_has_step(void) { return list_history_len > 0; }

static bool list_back_guard(void) {
	if (list_history_len == 0) {
		have_current_list = false;
		return false;
	}
	job_t previous = list_history[--list_history_len];
	have_current_list = true;
	current_list_job = previous;
	page_more = false;
	page_loading = false;
	start_worker();
	busy_show("loading");
	submit(&previous);
	return true;
}

static void run(const job_t *job, const char *waiting_text) {
	if (job_is_list(job->kind)) {
		bool same = have_current_list && current_list_job.kind == job->kind &&
					strcmp(current_list_job.id_text, job->id_text) == 0 &&
					strcmp(current_list_job.text, job->text) == 0;
		if (have_current_list && !same && lv_screen_active() == list_screen && list_history_len < LIST_HISTORY_DEPTH) {
			list_history[list_history_len++] = current_list_job;
		} else if (lv_screen_active() != list_screen) {
			list_history_len = 0;
		}
		current_list_job = *job;
		have_current_list = true;
		page_more = false;
		page_loading = false;
	}

	start_worker();
	if (job->kind != JOB_PLAY) {
		busy_show(waiting_text);
	}
	submit(job);
}

static void maybe_load_more(void) {
	if (page_loading || !page_more) {
		return;
	}
	if (lv_screen_active() != list_screen || !have_current_list || !job_is_list(current_list_job.kind) ||
		!job_pages(current_list_job.kind)) {
		return;
	}
	if (player_sheet_drag_active() || switcher_back_drag_active()) {
		return;
	}
	if (lv_obj_get_scroll_bottom(list_container) > lv_obj_get_height(list_container)) {
		return;
	}
	page_loading = true;
	job_t job = current_list_job;
	job.offset = result_count;
	start_worker();
	submit(&job);
}

// ---------------------------------------------------------------------------
// taps
// ---------------------------------------------------------------------------

static void row_clicked_cb(lv_event_t *e) {
	if (switcher_back_drag_active() || player_sheet_drag_active()) {
		return;
	}
	// The card's place in the pool is what the tap carries; the entry it is
	// showing is asked for, because the same card is one row one moment and
	// another the next.
	int index = row_entry((int)(intptr_t)lv_event_get_user_data(e));
	if (index < 0 || index >= result_count) {
		return;
	}

	job_t job = {0};

	switch (list_kind) {
	case JOB_ARTISTS:
	case JOB_FAV_ARTISTS:
	case JOB_SEARCH_ARTISTS:
	case JOB_ALBUM_ARTISTS:
		job.kind = JOB_ARTIST_ALBUMS;
		snprintf(job.id_text, sizeof(job.id_text), "%s", result_artists[index].id);
		snprintf(job.text, sizeof(job.text), "%s", result_artists[index].name);
		run(&job, "loading");
		return;

	// A year is a door to the records that came out in it.
	case JOB_YEARS:
		job.kind = JOB_YEAR_ALBUMS;
		job.index = result_years[index].year;
		snprintf(job.text, sizeof(job.text), "%d", result_years[index].year);
		run(&job, "loading");
		return;

	case JOB_ARTIST_ALBUMS:
	case JOB_NEWEST:
	case JOB_ALBUMS:
	case JOB_FAV_ALBUMS:
	case JOB_SEARCH_ALBUMS:
	case JOB_YEAR_ALBUMS:
	case JOB_FREQUENT:
		job.kind = JOB_ALBUM_TRACKS;
		snprintf(job.id_text, sizeof(job.id_text), "%s", result_albums[index].id);
		snprintf(job.text, sizeof(job.text), "%s", result_albums[index].title);
		run(&job, "loading");
		return;

	case JOB_GENRES:
		job.kind = JOB_GENRE_SONGS;
		snprintf(job.text, sizeof(job.text), "%s", result_genres[index].name);
		run(&job, "loading");
		return;

	case JOB_PLAYLISTS:
		if (playlist_pick_mode) {
			job.kind = JOB_PLAYLIST_ADD;
			snprintf(job.id_text, sizeof(job.id_text), "%s", result_playlists[index].id);
			snprintf(job.text, sizeof(job.text), "%s", pick_song_id);
			run(&job, "loading");
			return;
		}
		job.kind = JOB_PLAYLIST_TRACKS;
		snprintf(job.id_text, sizeof(job.id_text), "%s", result_playlists[index].id);
		snprintf(job.text, sizeof(job.text), "%s", result_playlists[index].name);
		run(&job, "loading");
		return;

	case JOB_ALBUM_TRACKS:
	case JOB_PLAYLIST_TRACKS:
	case JOB_RANDOM:
	case JOB_FAV_SONGS:
	case JOB_SEARCH_SONGS:
	case JOB_GENRE_SONGS:
	case JOB_ALL_TRACKS:
		job.kind = JOB_PLAY;
		job.index = index;
		run(&job, NULL);
		return;

	default:
		return;
	}
}

// ---------------------------------------------------------------------------
// sign in
// ---------------------------------------------------------------------------

static lv_obj_t *server_field;
static lv_obj_t *user_field;
static lv_obj_t *password_field;
static lv_obj_t *password_eye_icon;
static keyboard_t *login_keyboard;

static void password_eye_refresh(void) {
	bool hidden = lv_textarea_get_password_mode(password_field);
	lv_image_set_src(password_eye_icon, hidden ? &icon_eye : &icon_eye_off);
	keyboard_refresh_password(password_field);
}

static void password_eye_cb(lv_event_t *e) {
	(void)e;
	lv_textarea_set_password_mode(password_field, !lv_textarea_get_password_mode(password_field));
	password_eye_refresh();
}

static void focus_field(lv_obj_t *field) {
	lv_obj_t *fields[] = {server_field, user_field, password_field};
	for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		if (fields[i] == field) {
			lv_obj_add_state(fields[i], LV_STATE_FOCUSED);
			keyboard_show_caret(fields[i], true);
		} else {
			lv_obj_remove_state(fields[i], LV_STATE_FOCUSED);
			keyboard_show_caret(fields[i], false);
		}
	}
	keyboard_set_field(login_keyboard, field);
}

static void field_focus_cb(lv_event_t *e) { focus_field(lv_event_get_target(e)); }

static void login_accept_cb(lv_event_t *e) {
	(void)e;
	const char *server = lv_textarea_get_text(server_field);
	const char *user = lv_textarea_get_text(user_field);
	const char *password = lv_textarea_get_text(password_field);
	if (!server || !*server || !user || !*user || !password || !*password) {
		gui_notify_popup("A server, a user and a password are required.");
		return;
	}

	job_t job = {0};
	job.kind = JOB_LOGIN;
	snprintf(job.url, sizeof(job.url), "%s", server);
	snprintf(job.text, sizeof(job.text), "%s", user);
	snprintf(job.text2, sizeof(job.text2), "%s", password);
	run(&job, "loading");

	lv_textarea_set_text(password_field, "");
}

static lv_obj_t *make_field(lv_obj_t *parent, gui_config_t *cfg, const char *placeholder, int y) {
	lv_obj_t *field = lv_textarea_create(parent);
	lv_textarea_set_one_line(field, true);
	lv_textarea_set_placeholder_text(field, tr(placeholder));
	lv_obj_set_size(field, cfg->screen_width - 2 * cfg->padding, 62);
	lv_obj_set_scrollbar_mode(field, LV_SCROLLBAR_MODE_OFF);
	lv_obj_align(field, LV_ALIGN_TOP_LEFT, cfg->padding, y);
	lv_obj_add_style(field, &theme_style_card, 0);
	theme_card_shape(field, 12);

	lv_obj_set_style_shadow_width(field, 0, 0);
	lv_obj_set_style_pad_all(field, 14, 0);
	lv_obj_set_style_text_font(field, &font_ui_24, 0);
	keyboard_style_caret(field);
	lv_obj_add_event_cb(field, field_focus_cb, LV_EVENT_CLICKED, NULL);
	return field;
}

static void build_login_page(gui_config_t *cfg) {
	login_screen = lv_obj_create(NULL);
	lv_obj_add_style(login_screen, &theme_style_screen, 0);

	settingsrow_title(login_screen, cfg, "sign_in_to_subsonic");
	int top = settingsrow_content_top(cfg);

	server_field = make_field(login_screen, cfg, "server_address", top);
	user_field = make_field(login_screen, cfg, "username", top + 78);
	password_field = make_field(login_screen, cfg, "password", top + 156);

	keyboard_style_password(password_field, 0);
	lv_obj_set_style_pad_right(password_field, 60, 0);

	lv_obj_t *eye = lv_btn_create(login_screen);
	lv_obj_set_size(eye, 56, 56);
	lv_obj_align(eye, LV_ALIGN_TOP_RIGHT, -cfg->padding - 4, top + 156 + 3);
	lv_obj_set_style_bg_opa(eye, LV_OPA_TRANSP, 0);
	lv_obj_set_style_shadow_width(eye, 0, 0);
	lv_obj_set_style_border_width(eye, 0, 0);
	lv_obj_add_event_cb(eye, password_eye_cb, LV_EVENT_CLICKED, NULL);

	password_eye_icon = lv_image_create(eye);
	lv_obj_add_style(password_eye_icon, &theme_style_icon, 0);
	lv_obj_center(password_eye_icon);
	password_eye_refresh();

	lv_obj_t *note = lv_label_create(login_screen);
	lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
	lv_obj_set_width(note, cfg->screen_width - 2 * cfg->padding);
	lv_obj_align(note, LV_ALIGN_TOP_LEFT, cfg->padding, top + 234);
	lv_obj_add_style(note, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(note, &font_ui_18, 0);
	lv_label_set_text(note, tr("subsonic_login_note"));

	login_keyboard = keyboard_create(login_screen, cfg->screen_width, 316, server_field, NULL, "ok", login_accept_cb,
									 NULL);
	switcher_attach_back_gesture(login_screen);
}

// ---------------------------------------------------------------------------
// search
// ---------------------------------------------------------------------------

static lv_obj_t *search_field;
static lv_obj_t *search_clear_btn;
static keyboard_t *search_keyboard;
static int search_kind_index; // 0 songs, 1 albums, 2 artists
static lv_obj_t *search_pills[3];

static void paint_search_pills(void) {
	for (int i = 0; i < 3; i++) {
		bool on = i == search_kind_index;
		lv_obj_set_style_bg_color(search_pills[i], on ? theme()->accent : theme()->surface_pressed, 0);
		lv_obj_set_style_text_color(lv_obj_get_child(search_pills[i], 0), on ? lv_color_white() : theme()->text_primary,
									0);
	}
}

static void search_pill_cb(lv_event_t *e) {
	search_kind_index = (int)(intptr_t)lv_event_get_user_data(e);
	paint_search_pills();
}

static void refresh_search_clear(void) {
	if (!search_clear_btn) {
		return;
	}
	const char *text = lv_textarea_get_text(search_field);
	lv_obj_set_hidden(search_clear_btn, !(text && text[0]));
}

static void search_field_changed_cb(lv_event_t *e) {
	(void)e;
	refresh_search_clear();
}

static void search_clear_cb(lv_event_t *e) {
	(void)e;
	lv_textarea_set_text(search_field, "");
	keyboard_reset(search_keyboard);
	lv_obj_add_state(search_field, LV_STATE_FOCUSED);
	lv_obj_send_event(search_field, LV_EVENT_FOCUSED, NULL);
	refresh_search_clear();
}

static void search_accept_cb(lv_event_t *e) {
	(void)e;
	const char *text = lv_textarea_get_text(search_field);
	if (!text || !*text) {
		return;
	}

	job_t job = {0};
	job.kind = search_kind_index == 1 ? JOB_SEARCH_ALBUMS
									  : (search_kind_index == 2 ? JOB_SEARCH_ARTISTS : JOB_SEARCH_SONGS);
	snprintf(job.text, sizeof(job.text), "%s", text);
	run(&job, "searching");
}

static void open_search_category(int kind) {
	search_kind_index = kind < 0 || kind > 2 ? 0 : kind;
	paint_search_pills();
	lv_textarea_set_text(search_field, "");
	keyboard_reset(search_keyboard);
	lv_obj_add_state(search_field, LV_STATE_FOCUSED);
	lv_obj_send_event(search_field, LV_EVENT_FOCUSED, NULL);
	refresh_search_clear();
	switch_screen(search_screen);
}

// ---------------------------------------------------------------------------
// new playlist
// ---------------------------------------------------------------------------

static lv_obj_t *new_playlist_field;
static keyboard_t *new_playlist_keyboard;

static void new_playlist_accept_cb(lv_event_t *e) {
	(void)e;
	const char *name = lv_textarea_get_text(new_playlist_field);
	if (!name || !*name) {
		return;
	}
	job_t job = {0};
	job.kind = JOB_CREATE_PLAYLIST;
	snprintf(job.text, sizeof(job.text), "%s", name);
	run(&job, "loading");
}

static void open_new_playlist_cb(lv_event_t *e) {
	(void)e;
	lv_textarea_set_text(new_playlist_field, "");
	keyboard_reset(new_playlist_keyboard);
	lv_obj_add_state(new_playlist_field, LV_STATE_FOCUSED);
	lv_obj_send_event(new_playlist_field, LV_EVENT_FOCUSED, NULL);
	switch_screen(new_playlist_screen);
}

static void build_new_playlist_page(gui_config_t *cfg) {
	new_playlist_screen = lv_obj_create(NULL);
	lv_obj_add_style(new_playlist_screen, &theme_style_screen, 0);

	settingsrow_title(new_playlist_screen, cfg, "new_playlist");
	int top = settingsrow_content_top(cfg);

	new_playlist_field = lv_textarea_create(new_playlist_screen);
	lv_textarea_set_one_line(new_playlist_field, true);
	lv_textarea_set_placeholder_text(new_playlist_field, tr("playlist_name"));
	lv_obj_set_size(new_playlist_field, cfg->screen_width - 2 * cfg->padding, 62);
	lv_obj_set_scrollbar_mode(new_playlist_field, LV_SCROLLBAR_MODE_OFF);
	lv_obj_align(new_playlist_field, LV_ALIGN_TOP_LEFT, cfg->padding, top);
	lv_obj_add_style(new_playlist_field, &theme_style_card, 0);
	theme_card_shape(new_playlist_field, 12);
	lv_obj_set_style_shadow_width(new_playlist_field, 0, 0);
	lv_obj_set_style_pad_all(new_playlist_field, 14, 0);
	lv_obj_set_style_text_font(new_playlist_field, &font_ui_24, 0);
	keyboard_style_caret(new_playlist_field);

	new_playlist_keyboard = keyboard_create(new_playlist_screen, cfg->screen_width, 316, new_playlist_field, NULL,
										 "create", new_playlist_accept_cb, NULL);
	switcher_attach_back_gesture(new_playlist_screen);
}

// ---------------------------------------------------------------------------
// text page (artist biography, lyrics)
// ---------------------------------------------------------------------------

static lv_obj_t *text_screen;
static lv_obj_t *text_title;
static lv_obj_t *text_label;

static void build_text_page(gui_config_t *cfg) {
	text_screen = lv_obj_create(NULL);
	lv_obj_t *container = settingsrow_page(text_screen, cfg, "subsonic");
	text_title = settingsrow_page_title(text_screen);

	text_label = lv_label_create(container);
	lv_obj_set_width(text_label, lv_pct(100));
	lv_label_set_long_mode(text_label, LV_LABEL_LONG_WRAP);
	lv_obj_add_style(text_label, &theme_style_text, 0);
	lv_obj_set_style_text_font(text_label, &font_ui_20, 0);
	lv_obj_set_style_pad_bottom(text_label, 40, 0);

	switcher_attach_back_gesture(text_screen);
}

static void show_text_page(const char *title, const char *text) {
	if (!text_screen) {
		return;
	}
	lv_label_set_text(text_title, title && title[0] ? title : tr("subsonic"));
	lv_label_set_text(text_label, text && text[0] ? text : "");
	switch_screen(text_screen);
}

static void build_search_page(gui_config_t *cfg) {
	search_screen = lv_obj_create(NULL);
	lv_obj_add_style(search_screen, &theme_style_screen, 0);

	settingsrow_title(search_screen, cfg, "search_subsonic");
	int top = settingsrow_content_top(cfg);

	search_field = lv_textarea_create(search_screen);
	lv_textarea_set_one_line(search_field, true);
	lv_textarea_set_placeholder_text(search_field, tr("artist_album_or_track"));
	lv_obj_set_size(search_field, cfg->screen_width - 2 * cfg->padding, 62);
	lv_obj_set_scrollbar_mode(search_field, LV_SCROLLBAR_MODE_OFF);
	lv_obj_align(search_field, LV_ALIGN_TOP_LEFT, cfg->padding, top);
	lv_obj_add_style(search_field, &theme_style_card, 0);
	theme_card_shape(search_field, 12);
	lv_obj_set_style_shadow_width(search_field, 0, 0);
	lv_obj_set_style_pad_all(search_field, 14, 0);
	lv_obj_set_style_pad_right(search_field, 60, 0);
	lv_obj_set_style_text_font(search_field, &font_ui_24, 0);
	keyboard_style_caret(search_field);
	lv_obj_add_event_cb(search_field, search_field_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);

	search_clear_btn = lv_btn_create(search_screen);
	lv_obj_set_size(search_clear_btn, 56, 56);
	lv_obj_align(search_clear_btn, LV_ALIGN_TOP_RIGHT, -cfg->padding - 4, top + (62 - 56) / 2);
	lv_obj_set_style_bg_opa(search_clear_btn, LV_OPA_TRANSP, 0);
	lv_obj_set_style_shadow_width(search_clear_btn, 0, 0);
	lv_obj_set_style_border_width(search_clear_btn, 0, 0);
	lv_obj_set_style_pad_all(search_clear_btn, 0, 0);
	lv_obj_set_hidden(search_clear_btn, true);
	lv_obj_add_event_cb(search_clear_btn, search_clear_cb, LV_EVENT_CLICKED, NULL);

	lv_obj_t *clear_icon = lv_image_create(search_clear_btn);
	lv_image_set_src(clear_icon, &icon_clear);
	lv_obj_add_style(clear_icon, &theme_style_icon, 0);
	lv_obj_set_style_image_opa(clear_icon, LV_OPA_70, 0);
	lv_obj_center(clear_icon);

	static const char *const KINDS[] = {"songs", "albums", "artists"};
	for (int i = 0; i < 3; i++) {
		lv_obj_t *pill = lv_btn_create(search_screen);
		lv_obj_set_size(pill, 140, 52);
		lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_shadow_width(pill, 0, 0);
		lv_obj_set_style_border_width(pill, 0, 0);
		lv_obj_align(pill, LV_ALIGN_TOP_LEFT, cfg->padding + i * 150, top + 78);
		lv_obj_add_event_cb(pill, search_pill_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

		lv_obj_t *label = lv_label_create(pill);
		lv_label_set_text(label, tr(KINDS[i]));
		lv_obj_set_style_text_font(label, &font_ui_20, 0);
		lv_obj_center(label);
		search_pills[i] = pill;
	}
	paint_search_pills();

	search_keyboard = keyboard_create(search_screen, cfg->screen_width, 316, search_field, NULL, "ok",
									  search_accept_cb, NULL);
	switcher_attach_back_gesture(search_screen);
	theme_register_refresh(paint_search_pills);
}

static void open_login_cb(lv_event_t *e) {
	(void)e;
	if (subsonic_configured()) {
		lv_textarea_set_text(server_field, subsonic_server());
	} else {
		lv_textarea_set_text(server_field, "");
	}
	if (subsonic_user()[0]) {
		lv_textarea_set_text(user_field, subsonic_user());
	} else {
		lv_textarea_set_text(user_field, "");
	}
	lv_textarea_set_text(password_field, "");
	lv_textarea_set_password_mode(password_field, true);
	password_eye_refresh();
	keyboard_reset(login_keyboard);
	focus_field(server_field);
	switch_screen(login_screen);
}

// ---------------------------------------------------------------------------
// the main page
// ---------------------------------------------------------------------------

static lv_obj_t *home_grid;
static lv_obj_t *settings_btn;
static lv_obj_t *home_search_btn;
static gui_config_t *home_cfg;

// The magnifier goes with the settings gear on the home page, exactly where
// the Music page puts its own pair: the gear in the corner, the magnifier to
// its left.
static void home_search_cb(lv_event_t *e) {
	(void)e;
	open_search_category(0);
}

static void update_corner_buttons(void) {
	if (!settings_btn) {
		return;
	}
	lv_obj_set_hidden(settings_btn, !subsonic_logged_in());
	lv_obj_set_hidden(home_search_btn, !subsonic_logged_in());
}

// The corner button, on whichever screen it belongs to: the ordinary glyph and
// the ZERO drawing of the same thing, one of the two showing according to the
// theme. Same two pictures the system player's own lists wear, so the pages
// are read as one thing.
// Puts a corner button in its place in the strip, right to left from the
// corner. The strip is packed by whoever decides which of them are showing,
// so that a hidden one leaves no hole for the heading to clear.
static void corner_place(lv_obj_t *button, gui_config_t *cfg, int slot) {
	if (!button) {
		return;
	}
	lv_obj_align(button, LV_ALIGN_TOP_RIGHT, -cfg->padding - slot * (56 + 6), cfg->padding + cfg->top_bar_height);
}

static void corner_skin(lv_obj_t *button) {
	if (!button || lv_obj_get_child_count(button) < 2) {
		return;
	}
	lv_obj_set_hidden(lv_obj_get_child(button, 0), theme_is_zero());
	lv_obj_set_hidden(lv_obj_get_child(button, 1), !theme_is_zero());
}

static lv_obj_t *corner_button(lv_obj_t *parent, gui_config_t *cfg, int slot, const lv_image_dsc_t *glyph,
							   lv_event_cb_t cb, int zero_mode) {
	lv_obj_t *button = lv_btn_create(parent);
	lv_obj_set_size(button, 56, 56);
	lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, 0);
	lv_obj_set_style_border_width(button, 0, 0);
	lv_obj_set_style_shadow_width(button, 0, 0);
	lv_obj_set_style_pad_all(button, 0, 0);
	lv_obj_align(button, LV_ALIGN_TOP_RIGHT, -cfg->padding - slot * (56 + 6), cfg->padding + cfg->top_bar_height);

	lv_obj_t *icon = lv_image_create(button);
	lv_image_set_src(icon, glyph);
	lv_obj_add_style(icon, &theme_style_icon, 0);
	lv_obj_center(icon);

	if (zero_mode >= 0) {
		lv_obj_t *art = zero_art(button, zero_mode, 48, 48);
		lv_obj_center(art);
		corner_skin(button);
	}

	lv_obj_add_event_cb(button, cb, LV_EVENT_CLICKED, NULL);
	return button;
}

static void open_settings_cb(lv_event_t *e) {
	(void)e;
	switch_screen(settings_screen);
}

static void do_logout(void *user) {
	(void)user;
	subsonic_logout();
	subsoniccache_clear();
	rebuild_home();
	toast_success("signed_out");
}

static void logout_cb(lv_event_t *e) {
	(void)e;
	char message[160];
	snprintf(message, sizeof(message), tr("sign_out_subsonic_note"));
	confirm_show("sign_out", message, "leave", do_logout, NULL);
}

// ---------------------------------------------------------------------------
// downloads
// ---------------------------------------------------------------------------

static void downloads_tick_cb(lv_timer_t *timer) {
	if (!downloads_screen || lv_screen_active() != downloads_screen) {
		// Nothing to draw and nobody to draw it for: the timer stops itself
		// and is woken again when the Downloads page is opened. A progress
		// bar that is not on screen is worth no wake-ups at all.
		lv_timer_pause(timer);
		return;
	}

	long long done = 0, total = 0;
	subsonicdl_state_t state = subsonicdl_state(&done, &total);
	int pending = subsonicdl_pending();
	int completed = subsonicdl_completed();
	int failed = subsonicdl_failed();

	char title[SUBSONIC_TEXT_MAX];
	bool have_title = subsonicdl_current_title(title, sizeof(title));

	if (state == SUBSONICDL_RUNNING && have_title) {
		lv_label_set_text(downloads_title_label, title);
		int percent = total > 0 ? (int)((done * 100) / total) : 0;
		if (percent < 0) {
			percent = 0;
		}
		if (percent > 100) {
			percent = 100;
		}
		lv_bar_set_value(downloads_bar, percent, LV_ANIM_OFF);
		char detail[64];
		snprintf(detail, sizeof(detail), "%lld / %lld KB", done / 1024, total > 0 ? total / 1024 : 0);
		lv_label_set_text(downloads_state_label, detail);
	} else if (pending > 0) {
		lv_label_set_text(downloads_title_label, tr("waiting"));
		lv_bar_set_value(downloads_bar, 0, LV_ANIM_OFF);
		lv_label_set_text(downloads_state_label, "");
	} else {
		lv_label_set_text(downloads_title_label, tr("no_downloads"));
		lv_bar_set_value(downloads_bar, 0, LV_ANIM_OFF);
		lv_label_set_text(downloads_state_label, tr("download_complete"));
	}

	char counts[128];
	snprintf(counts, sizeof(counts), tr("download_status"), pending, completed, failed);
	lv_label_set_text(downloads_count_label, counts);
}

static void cancel_all_cb(lv_event_t *e) {
	(void)e;
	subsonicdl_cancel_all();
	toast_success("downloads_cancelled");
	downloads_tick_cb(NULL);
}

static void open_downloads_cb(lv_event_t *e) {
	(void)e;
	if (downloads_timer) {
		lv_timer_resume(downloads_timer); // the progress bar wants drawing again
	}
	switch_screen(downloads_screen);
}

static void open_downloaded_cb(lv_event_t *e) {
	(void)e;
	const char *folder = subsonicdl_root();
	if (!folder[0]) {
		gui_notify_popup(tr("download_no_card"));
		return;
	}
	browser_open_dir_public(folder);
	switch_screen(browser_screen);
}

static void build_downloads_page(gui_config_t *cfg) {
	downloads_screen = lv_obj_create(NULL);
	lv_obj_t *container = settingsrow_page(downloads_screen, cfg, "downloads");

	downloads_title_label = lv_label_create(container);
	lv_obj_set_width(downloads_title_label, lv_pct(100));
	lv_label_set_long_mode(downloads_title_label, LV_LABEL_LONG_DOT);
	lv_obj_add_style(downloads_title_label, &theme_style_text, 0);
	lv_obj_set_style_text_font(downloads_title_label, &font_ui_22, 0);

	downloads_bar = lv_bar_create(container);
	lv_obj_set_size(downloads_bar, lv_pct(100), 14);
	lv_bar_set_range(downloads_bar, 0, 100);
	lv_obj_set_style_radius(downloads_bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
	lv_obj_set_style_radius(downloads_bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
	lv_obj_set_style_bg_color(downloads_bar, theme()->surface_pressed, LV_PART_MAIN);
	lv_obj_set_style_bg_color(downloads_bar, theme()->accent, LV_PART_INDICATOR);

	downloads_state_label = lv_label_create(container);
	lv_obj_set_width(downloads_state_label, lv_pct(100));
	lv_obj_add_style(downloads_state_label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(downloads_state_label, &font_ui_18, 0);

	downloads_count_label = lv_label_create(container);
	lv_obj_set_width(downloads_count_label, lv_pct(100));
	lv_label_set_long_mode(downloads_count_label, LV_LABEL_LONG_WRAP);
	lv_obj_add_style(downloads_count_label, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(downloads_count_label, &font_ui_18, 0);

	settingsrow_action(container, "cancel_all", cancel_all_cb, NULL);
	switcher_attach_back_gesture(downloads_screen);
}

static void offline_toggled_cb(lv_event_t *e) {
	offline_mode = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
	config_set_bool("subsonic", "offline", offline_mode);
	rebuild_home();
}

static void scrobble_toggled_cb(lv_event_t *e) {
	subsonic_set_scrobble_enabled(lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED));
}

// The page that arranges the home's tiles, the same one that arranges
// Música's: it is handed this page's tiles and knows nothing else about it.
static void rearrange_home_cb(lv_event_t *e) {
	(void)e;
	musictiles_arrange(&subsonic_tileset);
}

static void build_settings_page(gui_config_t *cfg) {
	settings_screen = lv_obj_create(NULL);
	lv_obj_t *container = settingsrow_page(settings_screen, cfg, "subsonic");

	lv_obj_t *account = lv_label_create(container);
	lv_obj_set_width(account, lv_pct(100));
	lv_label_set_long_mode(account, LV_LABEL_LONG_WRAP);
	lv_obj_add_style(account, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(account, &font_ui_20, 0);
	lv_label_set_text(account, subsonic_user()[0] ? subsonic_user() : tr("not_signed_in"));

	// Which tiles the home shows, and in what order.
	settingsrow_add(container, "subsonic_rearrange_home", NULL, rearrange_home_cb, NULL);

	lv_obj_t *scrobble_switch = NULL;
	settingsrow_toggle(container, "subsonic_scrobble", &scrobble_switch, scrobble_toggled_cb);
	if (subsonic_scrobble_enabled()) {
		lv_obj_add_state(scrobble_switch, LV_STATE_CHECKED);
	}

	lv_obj_t *offline_switch = NULL;
	settingsrow_toggle(container, "offline_mode", &offline_switch, offline_toggled_cb);
	if (offline_mode) {
		lv_obj_add_state(offline_switch, LV_STATE_CHECKED);
	}

	settingsrow_action(container, "leave", logout_cb, NULL);
	switcher_attach_back_gesture(settings_screen);
}

static void open_playlists_cb(lv_event_t *e) {
	(void)e;
	playlist_pick_mode = false;
	job_t job = {0};
	job.kind = JOB_PLAYLISTS;
	run(&job, "loading");
}

static void open_wifi_settings_cb(lv_event_t *e) {
	(void)e;
	switch_screen(wifisettings_screen);
}

static bool wifi_is_connected(void) {
#ifdef HOST_BUILD
	return true;
#else
	wifi_status_t status;
	wifi_get_status(&status);
	return status.state == WIFI_STATE_CONNECTED && status.ip[0] != '\0';
#endif
}

static void home_job(job_kind_t kind) {
	job_t job = {0};
	job.kind = kind;
	run(&job, "loading");
}

static void act_all_tracks(void) { home_job(JOB_ALL_TRACKS); }
static void act_albums(void) { home_job(JOB_ALBUMS); }
static void act_artists(void) { home_job(JOB_ARTISTS); }
static void act_album_artists(void) { home_job(JOB_ALBUM_ARTISTS); }
static void act_genres(void) { home_job(JOB_GENRES); }
static void act_years(void) { home_job(JOB_YEARS); }
static void act_favourites(void) { home_job(JOB_FAV_SONGS); }
static void act_most_played(void) { home_job(JOB_FREQUENT); }
static void act_playlists(void) { open_playlists_cb(NULL); }
static void act_newest(void) { home_job(JOB_NEWEST); }
static void act_random(void) { home_job(JOB_RANDOM); }
static void act_downloaded(void) { open_downloaded_cb(NULL); }
static void act_downloads(void) { open_downloads_cb(NULL); }
static void act_wifi(void) { open_wifi_settings_cb(NULL); }
static void act_login(void) { open_login_cb(NULL); }

// ---------------------------------------------------------------------------
// The home's tiles, in an order the reader may set
//
// The same arrangement the system player's own Music page has: the tiles can
// be reordered and some left out, and both lists are kept in the config by the
// tiles' own names, so a tile a later build adds is simply one the saved lists
// do not mention and joins the end of the ones in use.
// ---------------------------------------------------------------------------

typedef struct {
	const char *id;    // its name in the config, never translated
	const char *label; // the translation tag of what it is called on screen
	const lv_image_dsc_t *icon;
	void (*action)(void);
} sub_tile_t;

static const sub_tile_t SUB_TILES[] = {
	{"all_tracks", "music_all_tracks", &icon_menu_all, act_all_tracks},
	{"albums", "albums", &icon_menu_album, act_albums},
	{"artists", "artists", &icon_menu_artist, act_artists},
	{"album_artists", "music_album_artists", &icon_menu_album_artist, act_album_artists},
	{"genres", "music_genres", &icon_menu_genre, act_genres},
	{"years", "music_year", &icon_menu_year, act_years},
	{"favourites", "favourites", &icon_menu_favourites, act_favourites},
	{"most_played", "music_most_played", &icon_menu_most_played, act_most_played},
	{"playlists", "playlists", &icon_menu_playlist, act_playlists},
	{"recently_added", "recently_added", &icon_menu_music, act_newest},
	{"random_songs", "random_songs", &icon_menu_explorer, act_random},
	{"downloaded_music", "downloaded_music", &icon_menu_file_explorer, act_downloaded},
	{"downloads", "downloads", &icon_menu_wifi_transfer, act_downloads},
};
#define SUB_TILE_COUNT ((int)(sizeof(SUB_TILES) / sizeof(SUB_TILES[0])))

static int tiles_in_use[SUB_TILE_COUNT];
static int tiles_in_use_n;
static int tiles_hidden[SUB_TILE_COUNT];
static int tiles_hidden_n;
static bool tiles_loaded;

static int tile_by_id(const char *id, size_t len) {
	for (int i = 0; i < SUB_TILE_COUNT; i++) {
		if (strlen(SUB_TILES[i].id) == len && strncmp(SUB_TILES[i].id, id, len) == 0) {
			return i;
		}
	}
	return -1;
}

static bool listed(const int *list, int n, int tile) {
	for (int i = 0; i < n; i++) {
		if (list[i] == tile) {
			return true;
		}
	}
	return false;
}

static int tiles_parse(const char *text, int *list) {
	int n = 0;
	const char *at = text ? text : "";
	while (*at) {
		const char *end = strchr(at, ',');
		size_t len = end ? (size_t)(end - at) : strlen(at);
		int tile = tile_by_id(at, len);
		if (tile >= 0 && !listed(tiles_in_use, tiles_in_use_n, tile) && !listed(tiles_hidden, tiles_hidden_n, tile) &&
			!listed(list, n, tile)) {
			list[n++] = tile;
		}
		if (!end) {
			break;
		}
		at = end + 1;
	}
	return n;
}

static void tiles_save(const char *key, const int *list, int n) {
	char text[256] = "";
	size_t used = 0;
	for (int i = 0; i < n; i++) {
		int wrote = snprintf(text + used, sizeof(text) - used, "%s%s", i ? "," : "", SUB_TILES[list[i]].id);
		if (wrote < 0 || (size_t)wrote >= sizeof(text) - used) {
			break;
		}
		used += (size_t)wrote;
	}
	config_set("subsonic", key, text);
}

static void tiles_load(void) {
	if (tiles_loaded) {
		return;
	}
	tiles_loaded = true;
	tiles_in_use_n = tiles_parse(config_get("subsonic", "tiles", ""), tiles_in_use);
	tiles_hidden_n = tiles_parse(config_get("subsonic", "tiles_hidden", ""), tiles_hidden);
	// Anything the saved lists do not mention is a tile a later build added:
	// it joins the end of the ones in use, so it is never invisible.
	for (int i = 0; i < SUB_TILE_COUNT; i++) {
		if (!listed(tiles_in_use, tiles_in_use_n, i) && !listed(tiles_hidden, tiles_hidden_n, i)) {
			tiles_in_use[tiles_in_use_n++] = i;
		}
	}
}

static void tiles_store(void) {
	tiles_save("tiles", tiles_in_use, tiles_in_use_n);
	tiles_save("tiles_hidden", tiles_hidden, tiles_hidden_n);
}

// The tileset interface, for the page that arranges tiles.
static int tileset_in_use_count(void) {
	tiles_load();
	return tiles_in_use_n;
}
static int tileset_in_use_at(int position) {
	tiles_load();
	return (position >= 0 && position < tiles_in_use_n) ? tiles_in_use[position] : 0;
}
static int tileset_hidden_count(void) {
	tiles_load();
	return tiles_hidden_n;
}
static int tileset_hidden_at(int position) {
	tiles_load();
	return (position >= 0 && position < tiles_hidden_n) ? tiles_hidden[position] : 0;
}
static void tileset_move_in_use(int tile, int position) {
	tiles_load();
	if (tile < 0 || tile >= SUB_TILE_COUNT || position < 0) {
		return;
	}
	for (int i = 0; i < tiles_hidden_n; i++) {
		if (tiles_hidden[i] == tile) {
			for (int k = i; k < tiles_hidden_n - 1; k++) {
				tiles_hidden[k] = tiles_hidden[k + 1];
			}
			tiles_hidden_n--;
			break;
		}
	}
	int from = -1;
	for (int i = 0; i < tiles_in_use_n; i++) {
		if (tiles_in_use[i] == tile) {
			from = i;
			break;
		}
	}
	if (from >= 0) {
		for (int i = from; i < tiles_in_use_n - 1; i++) {
			tiles_in_use[i] = tiles_in_use[i + 1];
		}
		tiles_in_use_n--;
	}
	if (position > tiles_in_use_n) {
		position = tiles_in_use_n;
	}
	for (int i = tiles_in_use_n; i > position; i--) {
		tiles_in_use[i] = tiles_in_use[i - 1];
	}
	tiles_in_use[position] = tile;
	tiles_in_use_n++;
	tiles_store();
	rebuild_home();
}

static bool tileset_move_hidden(int tile, int position) {
	tiles_load();
	if (tile < 0 || tile >= SUB_TILE_COUNT || tiles_in_use_n <= 1) {
		return false; // one tile always stays on the page
	}
	for (int i = 0; i < tiles_in_use_n; i++) {
		if (tiles_in_use[i] != tile) {
			continue;
		}
		for (int k = i; k < tiles_in_use_n - 1; k++) {
			tiles_in_use[k] = tiles_in_use[k + 1];
		}
		tiles_in_use_n--;
		break;
	}
	if (position < 0) {
		position = 0;
	}
	if (position > tiles_hidden_n) {
		position = tiles_hidden_n;
	}
	for (int i = tiles_hidden_n; i > position; i--) {
		tiles_hidden[i] = tiles_hidden[i - 1];
	}
	tiles_hidden[position] = tile;
	tiles_hidden_n++;
	tiles_store();
	rebuild_home();
	return true;
}

static const char *tileset_tag(int tile) { return (tile >= 0 && tile < SUB_TILE_COUNT) ? SUB_TILES[tile].label : ""; }
static const lv_image_dsc_t *tileset_icon(int tile) {
	return (tile >= 0 && tile < SUB_TILE_COUNT) ? SUB_TILES[tile].icon : &icon_menu_more;
}

const tileset_t subsonic_tileset = {
	.count = SUB_TILE_COUNT,
	.in_use_count = tileset_in_use_count,
	.in_use_at = tileset_in_use_at,
	.hidden_count = tileset_hidden_count,
	.hidden_at = tileset_hidden_at,
	.move_in_use = tileset_move_in_use,
	.move_hidden = tileset_move_hidden,
	.tag = tileset_tag,
	.icon = tileset_icon,
};

static void rebuild_home(void) {
	grid_entry_t entries[SUB_TILE_COUNT];
	int n = 0;

#define HOME_TILE(label, icon, action) entries[n++] = (grid_entry_t){(label), (icon), NULL, (action)}

	if (offline_mode) {
		HOME_TILE("downloaded_music", &icon_menu_file_explorer, act_downloaded);
		HOME_TILE("downloads", &icon_menu_wifi_transfer, act_downloads);
	} else if (!wifi_is_connected()) {
		HOME_TILE("wi_fi_settings", &icon_menu_wifi_settings, act_wifi);
		HOME_TILE("downloaded_music", &icon_menu_file_explorer, act_downloaded);
		HOME_TILE("downloads", &icon_menu_wifi_transfer, act_downloads);
	} else if (!subsonic_logged_in()) {
		HOME_TILE("sign_in", &icon_menu_streaming, act_login);
		HOME_TILE("downloaded_music", &icon_menu_file_explorer, act_downloaded);
		HOME_TILE("downloads", &icon_menu_wifi_transfer, act_downloads);
	} else {
		// The nine tiles of the system player's Music page and the ones a
		// server has and a card does not, in whatever order the reader has
		// put them and with whatever they have left out.
		tiles_load();
		for (int i = 0; i < tiles_in_use_n; i++) {
			const sub_tile_t *t = &SUB_TILES[tiles_in_use[i]];
			HOME_TILE(t->label, t->icon, t->action);
		}
	}
#undef HOME_TILE

	gridpage_set_entries(home_grid, home_cfg, entries, n, 2, 3, true);
	update_corner_buttons();
}

static void home_loaded_cb(lv_event_t *e) {
	(void)e;
	subsoniccache_set_root(storage_sd_root());
	qobuzart_set_root(storage_sd_root());
	rebuild_home();
}

bool subsonicpage_open_album(const char *album_id, const char *title) {
	if (!album_id || !album_id[0] || !subsonic_logged_in()) {
		return false;
	}
	job_t job = {0};
	job.kind = JOB_ALBUM_TRACKS;
	snprintf(job.id_text, sizeof(job.id_text), "%s", album_id);
	snprintf(job.text, sizeof(job.text), "%s", title && title[0] ? title : tr("subsonic"));
	run(&job, "loading");
	return true;
}

// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// The three tabs of the one Favourites page
//
// Favourites has three lists behind it -- the tracks, the albums and the
// artists -- and they share this screen, told apart by these, the way the
// search page groups its hits.
// ---------------------------------------------------------------------------

#define LIST_TABS_H 56
#define LIST_TABS_GAP 10

static lv_obj_t *list_tabs;
static lv_obj_t *list_tab_btn[3];
static int list_top;
static int list_body_h;

static void list_tab_paint(void) {
	for (int i = 0; i < 3; i++) {
		bool on = (i == 0 && list_kind == JOB_FAV_SONGS) || (i == 1 && list_kind == JOB_FAV_ALBUMS) ||
				  (i == 2 && list_kind == JOB_FAV_ARTISTS);
		lv_obj_set_style_bg_color(list_tab_btn[i], on ? theme()->accent : theme()->surface_pressed, 0);
		lv_obj_set_style_text_color(lv_obj_get_child(list_tab_btn[i], 0), on ? lv_color_white() : theme()->text_primary,
									0);
	}
}

static void list_tab_cb(lv_event_t *e) {
	if (switcher_back_drag_active() || player_sheet_drag_active()) {
		return;
	}
	int tab = (int)(intptr_t)lv_event_get_user_data(e);
	if (tab < 0 || tab > 2) {
		return;
	}
	job_t job = {0};
	job.kind = tab == 1 ? JOB_FAV_ALBUMS : (tab == 2 ? JOB_FAV_ARTISTS : JOB_FAV_SONGS);
	run(&job, "loading");
}

// The tabs take the top of the body, so the list starts under them. Every
// other list leaves the body where the page built it.
static void list_tabs_update(void) {
	bool on = favourite_list_kind(list_kind);
	lv_obj_set_hidden(list_tabs, !on);
	// The tabs take this much of the body when they are up, and nothing when
	// they are not. The height is what is left of the body either way: it was
	// the body's own height with the tabs' height taken off the top a second
	// time, which cut a strip off the bottom of every list.
	int taken = on ? LIST_TABS_H + LIST_TABS_GAP : 0;
	lv_obj_align(list_container, LV_ALIGN_TOP_LEFT, 0, list_top + taken);
	lv_obj_set_height(list_container, list_body_h - taken);
	lv_obj_align(list_empty, LV_ALIGN_TOP_MID, 0, list_top + taken + 100);
	if (on) {
		list_tab_paint();
	}
}

// ---------------------------------------------------------------------------
// The play button
//
// Three ways in, the same three the system player's own lists offer: deal the
// list shuffled, deal it as it stands, or add one track at random to whatever
// is already playing. Only on the lists of tracks -- an album list has no
// tracks here to deal until the server is asked for each record's, which is
// not what a tap on "play" should wait for.
// ---------------------------------------------------------------------------

static lv_obj_t *list_play_btn;

static void play_as_is(void *user) {
	(void)user;
	if (result_count <= 0) {
		return;
	}
	job_t job = {0};
	job.kind = JOB_PLAY;
	job.index = 0;
	run(&job, NULL);
}

static void play_shuffled_cb(void *user) {
	(void)user;
	if (result_count <= 0) {
		return;
	}
	job_t job = {0};
	job.kind = JOB_PLAY;
	job.index = rand() % result_count;
	job.flag = true;
	run(&job, NULL);
}

static void queue_random_cb(void *user) {
	(void)user;
	if (result_count <= 0) {
		return;
	}
	job_t job = {0};
	job.kind = JOB_ENQUEUE;
	job.index = rand() % result_count;
	run(&job, "loading");
}

static void list_play_cb(lv_event_t *e) {
	if (switcher_back_drag_active() || player_sheet_drag_active()) {
		return;
	}
	if (result_count <= 0) {
		return;
	}
	popover_item_t items[3];
	memset(items, 0, sizeof(items));
	items[0] = (popover_item_t){"medialist_play_in_random_order", play_shuffled_cb, NULL, false};
	items[1] = (popover_item_t){"medialist_play_in_sequence", play_as_is, NULL, false};
	items[2] = (popover_item_t){"medialist_queue_random_track", queue_random_cb, NULL, false};
	popover_show(lv_event_get_current_target(e), items, 3);
}

// The magnifier: the search, opened on the kind of thing this list is made
// of, so albums are searched among albums and not among tracks.
static void list_search_cb(lv_event_t *e) {
	(void)e;
	int kind = 0;
	if (album_list_kind(list_kind)) {
		kind = 1;
	} else if (artist_list_kind(list_kind)) {
		kind = 2;
	}
	open_search_category(kind);
}

static void build_list_page(gui_config_t *cfg) {
	list_screen = lv_obj_create(NULL);
	lv_obj_add_event_cb(list_screen, list_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	lv_obj_add_event_cb(list_screen, list_unloaded_cb, LV_EVENT_SCREEN_UNLOADED, NULL);
	list_container = settingsrow_page(list_screen, cfg, "subsonic");
	list_title = settingsrow_page_title(list_screen);

	list_cfg = cfg;
	list_top = settingsrow_content_top(cfg);
	list_body_h = cfg->screen_height - list_top;

	// Three buttons on the heading, the same three the system player's lists
	// wear: what to play, in which order, and the search. Which of them a list
	// has use for is fill_list()'s to say.
	corner_button(list_screen, cfg, 0, &icon_search, list_search_cb, ZERO_ICON_SEARCH);
	list_sort_btn = corner_button(list_screen, cfg, 1, &icon_sort_az, list_sort_cb, ZERO_ICON_SORT);
	list_play_btn = corner_button(list_screen, cfg, 2, &icon_circle_play, list_play_cb, ZERO_ICON_PLAY);
	lv_obj_set_hidden(list_play_btn, true);
	lv_obj_set_hidden(list_sort_btn, true);

	list_tabs = lv_obj_create(list_screen);
	lv_obj_set_size(list_tabs, cfg->screen_width - 2 * cfg->padding, LIST_TABS_H);
	lv_obj_align(list_tabs, LV_ALIGN_TOP_LEFT, cfg->padding, list_top);
	lv_obj_set_style_bg_opa(list_tabs, 0, 0);
	lv_obj_set_style_border_width(list_tabs, 0, 0);
	lv_obj_set_style_radius(list_tabs, 0, 0);
	lv_obj_set_style_pad_all(list_tabs, 0, 0);
	lv_obj_set_style_pad_column(list_tabs, 10, 0);
	lv_obj_set_scrollable(list_tabs, false);
	lv_obj_set_flex_flow(list_tabs, LV_FLEX_FLOW_ROW);

	static const char *const tab_name[3] = {"search_tracks_2", "albums", "artists"};
	for (int i = 0; i < 3; i++) {
		lv_obj_t *btn = lv_btn_create(list_tabs);
		lv_obj_set_height(btn, LIST_TABS_H);
		lv_obj_set_flex_grow(btn, 1);
		lv_obj_set_style_radius(btn, LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_shadow_width(btn, 0, 0);
		lv_obj_set_style_border_width(btn, 0, 0);
		lv_obj_set_style_pad_hor(btn, 8, 0);
		lv_obj_add_event_cb(btn, list_tab_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);

		lv_obj_t *label = lv_label_create(btn);
		lv_label_set_text(label, tr(tab_name[i]));
		lv_obj_set_style_text_font(label, &font_ui_20, 0);
		lv_obj_center(label);
		list_tab_btn[i] = btn;
	}
	lv_obj_set_hidden(list_tabs, true);

	list_empty = lv_label_create(list_screen);
	lv_label_set_text(list_empty, tr("no_results"));
	lv_obj_set_style_text_align(list_empty, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_add_style(list_empty, &theme_style_text_dim, 0);
	lv_obj_set_style_text_font(list_empty, &font_ui_24, 0);
	lv_obj_align(list_empty, LV_ALIGN_TOP_MID, 0, list_top + 100);
	lv_obj_set_hidden(list_empty, true);

	// As tall as the longest list, with the cards placed on it: the page
	// scrolls this rather than laying rows out one after another, which is
	// what lets a hundred rows be drawn with fourteen cards.
	list_body = lv_obj_create(list_container);
	lv_obj_set_width(list_body, lv_pct(100));
	lv_obj_set_height(list_body, 0);
	lv_obj_set_style_bg_opa(list_body, 0, 0);
	lv_obj_set_style_border_width(list_body, 0, 0);
	lv_obj_set_style_radius(list_body, 0, 0);
	lv_obj_set_style_pad_all(list_body, 0, 0);
	lv_obj_set_scrollable(list_body, false);
	lv_obj_set_event_bubble(list_body, true);
	for (int slot = 0; slot < ROW_POOL; slot++) {
		card_make(slot);
		lv_obj_set_hidden(card[slot].row, true);
	}

	// The one row that is not an entry: the line that makes a playlist. It is
	// made here once and shown at the top when this is the list of playlists,
	// rather than being a card that would have to be kept out of the pool.
	list_new_row = lv_btn_create(list_body);
	lv_obj_set_size(list_new_row, lv_pct(100), ROW_H);
	lv_obj_add_style(list_new_row, &theme_style_card, 0);
	lv_obj_add_style(list_new_row, &theme_style_card_pressed, LV_STATE_PRESSED);
	theme_card_shape(list_new_row, 12);
	lv_obj_set_style_shadow_width(list_new_row, 0, 0);
	lv_obj_set_style_pad_hor(list_new_row, 16, 0);
	lv_obj_set_scrollable(list_new_row, false);
	lv_obj_set_event_bubble(list_new_row, true);
	lv_obj_add_event_cb(list_new_row, new_row_clicked_cb, LV_EVENT_CLICKED, NULL);
	lv_obj_t *new_label = lv_label_create(list_new_row);
	lv_label_set_text(new_label, tr("new_playlist"));
	lv_obj_add_style(new_label, &theme_style_text, 0);
	lv_obj_set_style_text_font(new_label, &font_ui_24, 0);
	lv_obj_set_hidden(list_new_row, true);

	lv_obj_add_event_cb(list_container, list_scrolled_cb, LV_EVENT_SCROLL, NULL);
	switcher_attach_back_gesture(list_screen);
	switcher_set_back_guard(list_screen, list_back_guard);
	switcher_set_back_guard_peek(list_screen, list_back_has_step);
	player_sheet_attach_drag(list_screen, true);
	player_sheet_attach_drag(list_container, true);
}

static void download_done_async(void *user) {
	bool ok = (bool)(intptr_t)user;
	if (ok) {
		// One toast per batch, not per track: an album would otherwise bury
		// the screen in "download complete" cards.
		if (subsonicdl_pending() == 0) {
			toast_success("download_complete");
		}
	} else {
		gui_notify_popup("download_failed");
	}
	subsonicdl_acknowledge();
}

static void download_done(bool ok, const char *path) {
	(void)path;
	gui_post(download_done_async, (void *)(intptr_t)ok);
}









void subsonicpage_init(gui_config_t *cfg) {
	for (int i = 0; i < QOBUZART_SLOTS; i++) {
		slot_owner[i] = -1;
	}

	subsonic_screen = lv_obj_create(NULL);
	home_cfg = cfg;
	home_grid = gridpage_build(subsonic_screen, cfg, NULL, 0, 2, 3, true);
	gridpage_set_scrolling(home_grid);

	settingsrow_title_corner_slots(settingsrow_title(subsonic_screen, cfg, "subsonic"), cfg, 2);
	settings_btn = corner_button(subsonic_screen, cfg, 0, &icon_music_settings, open_settings_cb, 5);
	home_search_btn = corner_button(subsonic_screen, cfg, 1, &icon_search, home_search_cb, ZERO_ICON_SEARCH);

	build_list_page(cfg);
	build_settings_page(cfg);
	build_login_page(cfg);
	build_search_page(cfg);
	build_new_playlist_page(cfg);
	build_text_page(cfg);
	build_downloads_page(cfg);
	build_busy_layer();

	subsoniccache_set_slow_start_cb(on_slow_start);
	subsonicdl_set_done_cb(download_done);
	device_state_add_prepare_cb(subsonic_prepare_track);

	// These three run while the player is awake and stop when it is not: with
	// the screen dark there is nothing to draw and no queue to protect, and
	// waking the processor for it all night is exactly what the standby
	// handling exists to avoid.
	//
	// The periods are the shortest each thing is worth. The queue is watched
	// twice a second rather than five times: it exists to keep the files that
	// are playing from being thrown out of the cache, and two seconds is far
	// inside the time one track takes. The covers are looked for at a third
	// of the old rate, which nobody sees -- they arrive a fifth of a second
	// later on a page that is still settling.
	queue_watch_timer = lv_timer_create(queue_watch_cb, 2000, NULL);
	// Not stopped altogether while the screen is dark: music is often left
	// playing that way, and this is what keeps the files being played from
	// being thrown out of the cache. Fifteen times less often instead, which
	// is still many times per track.
	power_slow_in_standby(queue_watch_timer, 30000);
	downloads_timer = lv_timer_create(downloads_tick_cb, 500, NULL);
	lv_timer_pause(downloads_timer); // nothing to show until the page opens
	power_pause_in_standby(downloads_timer);
	art_timer = lv_timer_create(art_poll_cb, 300, NULL);
	power_pause_in_standby(art_timer);
	lv_timer_pause(art_timer);
	art_drop_timer = lv_timer_create(art_drop_cb, ART_DROP_DELAY_MS, NULL);
	lv_timer_pause(art_drop_timer);

	qobuzart_set_root(storage_sd_root());
	subsoniccache_set_root(storage_sd_root());
	offline_mode = config_get_bool("subsonic", "offline", false);
	rebuild_home();

	lv_obj_add_event_cb(subsonic_screen, home_loaded_cb, LV_EVENT_SCREEN_LOADED, NULL);
	switcher_attach_back_gesture(subsonic_screen);
	player_sheet_attach_drag(subsonic_screen, true);

}
