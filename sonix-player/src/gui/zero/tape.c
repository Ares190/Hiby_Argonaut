#include "tape.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "design.h"
#include "src/gui/fonts/fonts.h"
#include "src/gui/library/playlistpage.h"
#include "src/gui/settings/musicsettings.h"
#include "src/gui/nowplaying/player.h"
#include "src/gui/nowplaying/trackmenu.h"
#include "src/gui/shell/icons.h"
#include "src/gui/shell/popover.h"
#include "src/gui/shell/switcher.h"
#include "src/gui/shell/theme.h"
#include "src/gui/zero/flow.h"
#include "src/gui/zero/sport.h"
#include "src/system/core/config.h"
#include "src/system/core/lang.h"
#include "src/system/device/power.h"
#include "src/system/playback/device_state.h"

/* TAPE, the cassette arrangement of the now-playing page.
 *
 * The body, the window and the two reels are drawn from primitives, so there
 * are no bitmaps to load and nothing to scale: the shell is the same black or
 * light surface as the rest of ZERO and every coloured part takes the accent
 * in force. Only the two 96x96 reel objects are invalidated as the tape turns;
 * the rest of the page is drawn once per state change, like FLOW's queue.
 *
 * The reels turn on a timer whose period is the animation rate: 40 ms (25 fps)
 * by default, and the `screen/tape_anim_ms` config entry may slow it to 50 or
 * 66 ms (20 or 15 fps) on a device that cannot keep up. The timer does nothing
 * at all -- no invalidation, no drawing -- when the sound is paused, the screen
 * is off, the words are up or another page is on show. */

#define TAPE_REEL_MAX 130
#define TAPE_POOL 8
#define TAPE_ANIM_MS 40	  // 25 fps; the config may lower this to 15 fps
#define TAPE_DEG_PER_S 60 // one revolution every six seconds

static lv_obj_t *screen, *cassette, *reel_l, *reel_r, *badge, *tape_label;
static lv_obj_t *title, *artist, *elapsed, *total, *seek, *play_icon;
static lv_obj_t *prev, *next, *mode, *mode_icon, *more, *more_icon;
static lv_obj_t *live_dot, *live_label;
static lv_obj_t *lyrics_view, *lyrics_body, *lyrics_note;
static lv_obj_t *tape_dots;
static lv_obj_t *lyric_rows[TAPE_POOL];
static int lyric_indices[TAPE_POOL], *lyric_offsets, lyric_count, lyric_active = -1;
static unsigned lyric_revision = UINT_MAX;
static bool lyrics_mode, lyric_ready;
static uint32_t lyric_user_until;
static int lyric_font_height;
static lv_timer_t *timer, *spin;
static int32_t tape_angle;
static uint32_t spin_ms = TAPE_ANIM_MS;
static int tape_pack_pct;
static bool scrubbing;
static lv_obj_t *more_anchor;

static void refresh(void);

/* The reels are drawn by hand, so a theme or accent change has to ask for them
 * again; everything else carries a style that the shell updates itself. */
static void theme_refresh(void) {
	if (!screen) {
		return;
	}
	lv_obj_invalidate(cassette);
	if (tape_dots) lv_obj_invalidate(tape_dots);
	lv_obj_invalidate(reel_l);
	lv_obj_invalidate(reel_r);
}

static void caption(lv_obj_t *label, const char *text) {
	if (strcmp(lv_label_get_text(label), text)) {
		lv_label_set_text(label, text);
	}
}

/* The cassette's geometry, in body coordinates. The window is the wide band
 * the two reels sit in; the head opening lives below it. Both follow the body
 * size, so 480x800 and the shorter 480x720 keep their proportions. */
/* Local drawing helpers. All dimensions are in physical screen pixels. */
static void tape_window(int w, int h, int *x, int *y, int *ww, int *wh) {
    *x = 18; *ww = w - 36; *y = h * 27 / 100;
    *wh = h * 40 / 100;
}
static void tape_rect(lv_layer_t *l, int x, int y, int w, int h, int rad,
                      lv_color_t fill, lv_color_t edge, int border) {
    if (w <= 0 || h <= 0) return;
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.bg_color = fill; d.bg_opa = LV_OPA_COVER; d.radius = rad;
    d.border_color = edge; d.border_opa = LV_OPA_COVER; d.border_width = border;
    lv_area_t a = {x,y,x+w-1,y+h-1}; lv_draw_rect(l,&d,&a);
}
static void tape_line(lv_layer_t *l,int x,int y,int xx,int yy,int width,lv_color_t col) {
    lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d);
    d.p1.x=x; d.p1.y=y; d.p2.x=xx; d.p2.y=yy;
    d.color=col; d.width=width; d.opa=LV_OPA_COVER; lv_draw_line(l,&d);
}
static void tape_circle(lv_layer_t *l,int x,int y,int r,uint32_t fill,uint32_t edge,int border) {
    tape_rect(l,x-r,y-r,2*r+1,2*r+1,LV_RADIUS_CIRCLE,lv_color_hex(fill),lv_color_hex(edge),border);
}
/* Decorative dot-matrix silhouette. Not a measured audio spectrum.
 * Separate object: no per-frame redraw or audio processing is needed. */
static void tape_dots_draw(lv_event_t *e) {
    static const uint8_t heights[] = {
        1,2,2,3,4,3,6,9,7,5,4,8,11,8,5,3,6,8,6,4,3,5,3,2,4,5,3,2,1,1
    };
    lv_obj_t *obj = lv_event_get_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    const int n = (int)(sizeof(heights) / sizeof(heights[0]));
    int w = lv_area_get_width(&a), h = lv_area_get_height(&a);
    int pitch = (w - 8) / (n - 1);
    if (pitch > 11) pitch = 11;
    int step = (h - 6) / 10;
    if (step > 8) step = 8;
    if (pitch < 5 || step < 4) return;
    int x0 = a.x1 + (w - (n - 1) * pitch) / 2;
    int y0 = a.y2 - 3;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.border_width = 0;
    d.bg_color = theme_zero_color(ZERO_GREY);
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < heights[i]; ++j) {
            int x = x0 + i * pitch, y = y0 - j * step;
            d.bg_opa = (lv_opa_t)(65 + j * 9);
            lv_area_t dot = {x - 2, y - 2, x + 2, y + 2};
            lv_draw_rect(layer, &d, &dot);
        }
    }
}

static void tape_screw(lv_layer_t *l,int x,int y) {
    tape_circle(l,x,y,9,0x555555,0x999999,1);
    tape_circle(l,x,y,6,0x292929,0xBBBBBB,1);
    tape_line(l,x-4,y,x+4,y,2,lv_color_hex(0x101010));
    tape_line(l,x,y-4,x,y+4,2,lv_color_hex(0x101010));
}
static void cassette_draw(lv_event_t *e) {
    lv_obj_t *obj=lv_event_get_target(e); lv_layer_t *l=lv_event_get_layer(e);
    lv_area_t a; lv_obj_get_coords(obj,&a);
    int x=a.x1,y=a.y1,w=lv_area_get_width(&a),h=lv_area_get_height(&a);
    bool dark=theme_is_dark();
    lv_color_t shell=lv_color_hex(dark?0x292A2A:0xCFD0CD);
    lv_color_t face=lv_color_hex(dark?0x101111:0xE2E2DF);
    lv_color_t edge=lv_color_hex(dark?0x626666:0x969995);
    lv_color_t shine=lv_color_hex(dark?0x858888:0xFFFFFF);
    lv_color_t accent=theme_zero_color(ZERO_RED);
    tape_rect(l,x,y,w,h,13,shell,edge,2);
    tape_rect(l,x+5,y+5,w-10,h-10,10,shell,shine,1);
    tape_rect(l,x+15,y+17,w-30,h-34,8,face,edge,1);
    tape_line(l,x+18,y+11,x+w-19,y+11,1,shine);
    int wx,wy,ww,wh; tape_window(w,h,&wx,&wy,&ww,&wh);
    int cy=y+wy+wh/2;
    /* The window is a smoked insert. The reels sit above its dark tape path. */
    tape_rect(l,x+wx,y+wy,ww,wh,6,lv_color_hex(0x151617),edge,1);
    tape_rect(l,x+wx+3,y+wy+3,ww-6,wh-6,4,lv_color_hex(0x090A0A),lv_color_hex(0x343636),1);
    int cl=x+wx+ww*27/100, cr=x+wx+ww*73/100;
    tape_rect(l,cl,cy-wh/3,cr-cl,wh*2/3,3,lv_color_hex(0x242321),lv_color_hex(0x383633),1);
    tape_line(l,cl,cy-wh/3+3,cr,cy-wh/3+3,2,lv_color_hex(0x51504B));
    tape_line(l,cl,cy+wh/3-2,cr,cy+wh/3-2,2,lv_color_hex(0x080808));
    /* Stepped stripes outside the hubs, not through the middle window. */
    int d=wh-8; if(d>TAPE_REEL_MAX)d=TAPE_REEL_MAX; if(d<72)d=72;
    for(int i=0;i<5;i++) {
        int ly=cy+4+i*5, ry=cy-24+i*5;
        tape_line(l,x+wx+2,ly,cl-d/2+8,ly,i==4?4:2,accent);
        tape_line(l,cr+d/2-8,ry,x+wx+ww-3,ry,i==4?4:2,accent);
    }
    tape_line(l,x+22,y+wy-7,x+w-23,y+wy-7,1,edge);
    /* Moulded head section: layered trapezoid, guide holes, ridged base. */
    int cx=x+w/2, ty=y+h-45, by=y+h-5, tw=w*34/100,bw=w*38/100;
    lv_draw_triangle_dsc_t t; lv_draw_triangle_dsc_init(&t);
    t.color=shell; t.opa=LV_OPA_COVER;
    t.p[0].x=cx-tw;t.p[0].y=ty;t.p[1].x=cx+tw;t.p[1].y=ty;t.p[2].x=cx+bw;t.p[2].y=by;
    lv_draw_triangle(l,&t);t.p[1].x=cx-bw;t.p[1].y=by;lv_draw_triangle(l,&t);
    tape_line(l,cx-tw,ty,cx+tw,ty,2,shine);
    tape_line(l,cx-tw,ty,cx-bw,by,2,edge);
    tape_line(l,cx+tw,ty,cx+bw,by,2,edge);
    for(int i=0;i<3;i++) tape_line(l,cx-45,ty+10+i*5,cx+45,ty+10+i*5,1,edge);
    tape_circle(l,cx-106,by-13,9,0x171818,0x777777,1);
    tape_circle(l,cx+106,by-13,9,0x171818,0x777777,1);
    tape_circle(l,cx-66,by-10,5,0x171818,0x777777,1);
    tape_circle(l,cx+66,by-10,5,0x171818,0x777777,1);
    tape_screw(l,x+13,y+13); tape_screw(l,x+w-14,y+13);
    tape_screw(l,x+13,y+h-14); tape_screw(l,x+w-14,y+h-14);
}
static void reel_draw(lv_event_t *e) {
    lv_obj_t *obj=lv_event_get_target(e); lv_layer_t *l=lv_event_get_layer(e);
    lv_area_t a; lv_obj_get_coords(obj,&a);
    int w=lv_area_get_width(&a),h=lv_area_get_height(&a);
    int x=a.x1+w/2,y=a.y1+h/2,R=(w<h?w:h)/2-2;
    int hub=R*73/100, hole=R*44/100;
    /* Wound tape grows outward from the hub, not inward from the rim. */
    int p=obj==reel_r?tape_pack_pct:100-tape_pack_pct;
    int pack=hub+(R-hub)*p/100;
    tape_circle(l,x,y,pack,0x262421,0x45423D,1);
    for(int r=hub+3;r<pack;r+=4) {
        lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
        d.center.x=x; d.center.y=y; d.radius=r; d.width=1;
        d.color=lv_color_hex(0x514D46);d.opa=LV_OPA_40;d.start_angle=0;d.end_angle=360;
        lv_draw_arc(l,&d);
    }
    /* Broad pale translucent-looking hub, concentric bevels and open centre. */
    tape_circle(l,x,y,hub,0x777B7B,0xC8CCCC,1);
    tape_circle(l,x,y,hub-3,0xD5D8D6,0xF5F6F4,1);
    tape_circle(l,x,y,hub-7,0x989D9C,0x686D6C,1);
    tape_circle(l,x,y,hole+4,0xE2E4DF,0xF7F7F2,1);
    tape_circle(l,x,y,hole,0x090A0A,0x555957,1);
    /* Six inward-facing square teeth and outer slots rotate together. */
    for(int i=0;i<6;i++) {
        double ang=(tape_angle/10.0+i*60.0)*3.14159265358979/180.0;
        double co=cos(ang),si=sin(ang);
        int r1=hole-5,r2=hole+3;
        tape_line(l,x+(int)(co*r1),y+(int)(si*r1),x+(int)(co*r2),y+(int)(si*r2),5,lv_color_hex(0xE1E3DF));
        double t=ang+0.5235987755983;
        int rr=hub-5;
        tape_line(l,x+(int)(cos(t)*(rr-4)),y+(int)(sin(t)*(rr-4)),x+(int)(cos(t)*rr),y+(int)(sin(t)*rr),4,lv_color_hex(0x535756));
    }
}

/* One frame of the tape: a fixed angular step, and only the reels invalidated.
 * Audio status decides whether there is anything to do, so a paused track
 * costs one cheap comparison every TAPE_ANIM_MS. */
static void spin_tick(lv_timer_t *t) {
	(void)t;
	if (!screen || lv_screen_active() != screen || lyrics_mode || !power_screen_is_on()) {
		return;
	}
	device_state_t state;
	device_state_get(&state);
	if (state.status != AUDIO_STATUS_PLAYING) {
		return;
	}
	// A radio has no position and no tape to move; the reels stay still.
	if (state.live) {
		return;
	}
	tape_angle = (tape_angle + TAPE_DEG_PER_S * 10 * (int32_t)spin_ms / 1000) % 3600;
	lv_obj_invalidate(reel_l);
	lv_obj_invalidate(reel_r);
}

static void clock_text(char *s, size_t cap, double value) {
	int t = isfinite(value) && value > 0 ? (int)fmin(value, 359999) : 0;
	if (t >= 3600) {
		snprintf(s, cap, "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
	} else {
		snprintf(s, cap, "%d:%02d", t / 60, t % 60);
	}
}

static void seek_cb(lv_event_t *e) {
	lv_event_code_t code = lv_event_get_code(e);
	if (code == LV_EVENT_PRESSED) {
		scrubbing = true;
	}
	if (code == LV_EVENT_PRESS_LOST) {
		scrubbing = false;
		refresh();
		return;
	}
	if (code == LV_EVENT_RELEASED) {
		device_state_t state;
		device_state_get(&state);
		if (scrubbing && !state.live && isfinite(state.progress_total_secs) && state.progress_total_secs > 0) {
			device_state_seek(state.progress_total_secs * lv_slider_get_value(seek) / 1000.0);
		}
		scrubbing = false;
		refresh();
	}
}

static void transport(lv_event_t *e) {
	if (switcher_back_drag_active()) {
		return;
	}
	intptr_t action = (intptr_t)lv_event_get_user_data(e);
	if (action < 0) {
		player_screen_prev();
	} else if (action > 0) {
		player_screen_next();
	} else {
		player_key_play_pause();
	}
	refresh();
}

static void mode_cb(lv_event_t *e) {
	player_aux_mode_event(e);
	refresh();
}

/* ------------------------------------------------------------------------- */
/* The words, over the cassette                                               */
/* ------------------------------------------------------------------------- */

static void lyrics_bind(void) {
	if (!lyrics_mode || !lyric_offsets) {
		return;
	}
	bool loaded;
	unsigned rev;
	const lyrics_t *words = player_lyrics_snapshot(&loaded, &rev);
	if (!loaded || !words || rev != lyric_revision || words->count != lyric_count) {
		return;
	}
	int y = lv_obj_get_scroll_y(lyrics_view), lo = 0, hi = lyric_count;
	while (lo < hi) {
		int mid = lo + (hi - lo) / 2;
		if (lyric_offsets[mid + 1] <= y) {
			lo = mid + 1;
		} else {
			hi = mid;
		}
	}
	for (int i = 0; i < TAPE_POOL; i++) {
		int line = lo + i;
		lv_obj_t *label = lyric_rows[i];
		if (line >= lyric_count) {
			lv_obj_set_hidden(label, true);
			lyric_indices[i] = -1;
			continue;
		}
		if (lyric_indices[i] != line) {
			lyric_indices[i] = line;
			lv_label_set_text(label, words->lines[line].text[0] ? words->lines[line].text : " ");
			lv_obj_set_y(label, lyric_offsets[line]);
			lv_obj_set_height(label, lyric_offsets[line + 1] - lyric_offsets[line] - 16);
		}
		uint32_t role = words->synced && line == lyric_active ? ZERO_RED : ZERO_WHITE;
		if (!lv_color_eq(lv_obj_get_style_text_color(label, 0), theme_zero_color(role))) {
			theme_zero_style(label, LV_STYLE_TEXT_COLOR, role, 0);
		}
		lv_opa_t opacity = words->synced && line != lyric_active ? LV_OPA_70 : LV_OPA_COVER;
		if (lv_obj_get_style_text_opa(label, 0) != opacity) {
			lv_obj_set_style_text_opa(label, opacity, 0);
		}
		lv_obj_set_hidden(label, false);
	}
}

static void lyrics_scroll(lv_event_t *e) {
	if (lv_event_get_code(e) == LV_EVENT_SCROLL_BEGIN) {
		lyric_user_until = lv_tick_get() + 6000;
	}
	lyrics_bind();
}

static void lyrics_refresh(const device_state_t *state) {
	bool loaded;
	unsigned rev;
	const lyrics_t *words = player_lyrics_snapshot(&loaded, &rev);
	int n = words ? words->count : 0;
	int font_height = lv_font_get_line_height(&font_ui_24);
	if (rev != lyric_revision || loaded != lyric_ready || n != lyric_count || font_height != lyric_font_height) {
		free(lyric_offsets);
		lyric_offsets = NULL;
		lyric_revision = rev;
		lyric_ready = loaded;
		lyric_count = n;
		lyric_active = -1;
		lyric_user_until = 0;
		lyric_font_height = font_height;
		for (int i = 0; i < TAPE_POOL; i++) {
			lyric_indices[i] = -1;
			lv_obj_set_hidden(lyric_rows[i], true);
		}
		if (loaded && n > 0 && n <= 4000) {
			lyric_offsets = calloc((size_t)n + 1, sizeof(*lyric_offsets));
			if (lyric_offsets) {
				lv_obj_update_layout(lyrics_view);
				int width = lv_obj_get_width(lyrics_view);
				for (int i = 0; i < n; i++) {
					lv_point_t size;
					lv_text_get_size(&size, words->lines[i].text, &font_ui_24, 0, 6, width, LV_TEXT_FLAG_NONE);
					int minimum = font_height > 48 ? font_height : 48;
					int height = size.y > minimum ? size.y : minimum;
					lyric_offsets[i + 1] = lyric_offsets[i] + height + 16;
				}
			}
		}
		lv_obj_set_height(lyrics_body, lyric_offsets ? lyric_offsets[n] : 1);
		lv_obj_scroll_to_y(lyrics_view, 0, LV_ANIM_OFF);
	}
	bool show_note = !lyric_offsets;
	lv_obj_set_hidden(lyrics_note, !show_note);
	if (show_note) {
		caption(lyrics_note, !loaded ? tr("zero_lyrics_loading") : n > 0 ? tr("zero_lyrics_error") : tr("zero_lyrics_missing"));
		return;
	}
	int active = words->synced ? lyrics_line_at(words, (int32_t)fmin(fmax(state->progress_current_secs * 1000, 0), INT32_MAX)) : -1;
	if (active != lyric_active) {
		lyric_active = active;
	}
	if (words->synced && active >= 0 && (!lyric_user_until || (int32_t)(lv_tick_get() - lyric_user_until) >= 0)) {
		int target = lyric_offsets[active] - lv_obj_get_height(lyrics_view) / 3;
		if (target < 0) {
			target = 0;
		}
		if (lv_obj_get_scroll_y(lyrics_view) != target) {
			lv_obj_scroll_to_y(lyrics_view, target, LV_ANIM_OFF);
		}
	}
	lyrics_bind();
}

static bool swipe_track;
static lv_point_t swipe_from;
// Whether the file playing has words to show, and whether the reader has
// answered at all. The read is asynchronous, so the two questions differ.
static bool lyrics_state(bool *loaded_out) {
	bool loaded;
	unsigned rev;
	const lyrics_t *words = player_lyrics_snapshot(&loaded, &rev);
	if (loaded_out) {
		*loaded_out = loaded;
	}
	return loaded && words && words->count > 0;
}

static bool lyrics_offer_pending;

// The words page, from the menu or a swipe. With `offer`, a local track that
// has no words never opens the page: it asks the player's "Download the
// lyrics?" question instead, exactly as a swipe does in Standard and Waveform.
// The online search path brings the page up itself and passes false.
static void lyrics_enter(bool offer) {
	if (offer) {
		device_state_t state;
		device_state_get(&state);
		if (!state.live && state.current_file[0]) {
			bool loaded = false;
			bool words = lyrics_state(&loaded);
			if (loaded && !words) {
				// Known to have none: ask, and do not open an empty page.
				player_lyrics_offer_download();
				return;
			}
			// Still being read: show the page with its loading note and ask
			// once the reader answers with nothing.
			lyrics_offer_pending = !loaded;
		}
	}
	lyrics_mode = true;
	refresh();
}

static void cover_swipe_cb(lv_event_t *e) {
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *indev = lv_indev_active();
	if (!indev) {
		return;
	}
	if (code == LV_EVENT_PRESSED) {
		if (lyrics_mode) {
			return;
		}
		lv_indev_get_point(indev, &swipe_from);
		swipe_track = true;
		return;
	}
	if (!swipe_track) {
		return;
	}
	if (code == LV_EVENT_PRESSING) {
		lv_point_t p;
		lv_indev_get_point(indev, &p);
		int dx = p.x - swipe_from.x, dy = p.y - swipe_from.y;
		// Leftwards only, and clearly horizontal: a vertical drag is the page
		// being scrolled, not a request for the words.
		if (dx < -44 && LV_ABS(dx) > 2 * LV_ABS(dy)) {
			swipe_track = false;
			lyrics_enter(true);
		}
		return;
	}
	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		swipe_track = false;
	}
}

static void lyrics_back_release_cb(lv_event_t *e) {
	lv_event_code_t code = lv_event_get_code(e);
	lv_indev_t *indev = lv_indev_active();
	if (!indev) {
		return;
	}
	if (code == LV_EVENT_PRESSED) {
		lv_indev_get_point(indev, &swipe_from);
		swipe_track = true;
		return;
	}
	if (!swipe_track) {
		return;
	}
	if (code == LV_EVENT_PRESSING) {
		lv_point_t p;
		lv_indev_get_point(indev, &p);
		int dx = p.x - swipe_from.x, dy = p.y - swipe_from.y;
		if (dx > 44 && LV_ABS(dx) > 2 * LV_ABS(dy)) {
			swipe_track = false;
			// Exactly what the chevron does: the page's guard turns this into
			// "back to the cassette" while the words are open.
			back_btn_cb(NULL);
		}
		return;
	}
	if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
		swipe_track = false;
	}
}

// A tap on a line plays from its time, the same as in the player's own lyrics
// page. Only timed lines do anything.
static void lyrics_seek_cb(lv_event_t *e) {
	(void)e;
	if (switcher_back_drag_active()) {
		return;
	}
	bool loaded;
	unsigned rev;
	const lyrics_t *words = player_lyrics_snapshot(&loaded, &rev);
	if (!loaded || !words || !words->synced || !lyric_offsets || lyric_count <= 0) {
		return;
	}
	lv_indev_t *indev = lv_indev_active();
	if (!indev) {
		return;
	}
	lv_point_t p;
	lv_indev_get_point(indev, &p);
	lv_area_t a;
	lv_obj_get_coords(lyrics_body, &a);
	int y = p.y - a.y1;
	int lo = 0, hi = lyric_count - 1, line = -1;
	while (lo <= hi) {
		int mid = (lo + hi) / 2;
		if (y < lyric_offsets[mid]) {
			hi = mid - 1;
		} else if (y >= lyric_offsets[mid + 1]) {
			lo = mid + 1;
		} else {
			line = mid;
			break;
		}
	}
	if (line < 0 || words->lines[line].ms < 0) {
		return;
	}
	device_state_seek(words->lines[line].ms / 1000.0);
}

static bool back_peek(void) { return lyrics_mode; }

static bool back_guard(void) {
	if (!lyrics_mode) {
		return false;
	}
	lyrics_mode = false;
	lyrics_offer_pending = false;
	refresh();
	return true;
}

/* ------------------------------------------------------------------------- */
/* The menu                                                                   */
/* ------------------------------------------------------------------------- */

static void lyrics_toggle_cb(void *user) {
	(void)user;
	if (lyrics_mode) {
		lyrics_mode = false;
		lyrics_offer_pending = false;
		refresh();
		return;
	}
	lyrics_enter(true);
}

static void lyrics_online_cb(void *user) {
	(void)user;
	player_lyrics_search_online();
}

static void queue_cb(void *user) {
	(void)user;
	trackmenu_open_queue();
}

static void playlist_cb(void *user) {
	(void)user;
	device_state_t state;
	device_state_get(&state);
	if (!state.current_file[0]) {
		return;
	}
	player_sheet_close(false);
	playlistpage_add_track(state.current_file);
	switcher_set_player_return(playlistpage_screen);
}

static void details_cb(void *user) {
	(void)user;
	player_sheet_close(false);
	switch_screen(details_screen);
	switcher_set_player_return(details_screen);
}

static void settings_cb(void *user) {
	(void)user;
	player_sheet_close(false);
	switch_screen(musicsettings_screen);
	switcher_set_player_return(musicsettings_screen);
}

static void playback_mode_cb(void *user) {
	(void)user;
	// The same arrangement chooser the other views offer; it ticks the current
	// one and opens whichever was picked.
	trackmenu_playback_mode(more_anchor);
}

static void menu_cb(lv_event_t *e) {
	if (switcher_back_drag_active() || player_sheet_drag_active()) {
		return;
	}
	more_anchor = lv_event_get_current_target(e);
	// The list of other playback functions is the one the other views offer,
	// with the mode switch added at the end. The words entry flips its label
	// with the overlay it controls.
	popover_item_t items[7];
	int n = 0;
	items[n].label = lyrics_mode ? "trackmenu_hide_lyrics" : "trackmenu_lyrics";
	items[n].action = lyrics_toggle_cb;
	items[n].user = NULL;
	items[n].checked = false;
	n++;
	items[n] = (popover_item_t){"lyrics_search_online", lyrics_online_cb, NULL, false};
	n++;
	items[n] = (popover_item_t){"trackmenu_queue", queue_cb, NULL, false};
	n++;
	items[n] = (popover_item_t){"add_to_playlist", playlist_cb, NULL, false};
	n++;
	items[n] = (popover_item_t){"details", details_cb, NULL, false};
	n++;
	items[n] = (popover_item_t){"trackmenu_playback_mode", playback_mode_cb, NULL, false};
	n++;
	items[n] = (popover_item_t){"settings", settings_cb, NULL, false};
	n++;
	popover_show(more_anchor, items, n);
}

/* ------------------------------------------------------------------------- */
/* The page                                                                   */
/* ------------------------------------------------------------------------- */

static lv_obj_t *text(lv_obj_t *parent, const char *s, int x, int y, int w, const lv_font_t *font, uint32_t color) {
	lv_obj_t *l = lv_label_create(parent);
	lv_obj_set_pos(l, x, y);
	lv_obj_set_width(l, w);
	lv_label_set_text(l, s);
	lv_obj_set_style_text_font(l, font, 0);
	theme_zero_style(l, LV_STYLE_TEXT_COLOR, color, 0);
	return l;
}

static lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, uint32_t bg) {
	lv_obj_t *b = lv_button_create(parent);
	lv_obj_remove_style_all(b);
	lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
	lv_obj_set_pos(b, x, y);
	lv_obj_set_size(b, w, h);
	theme_zero_style(b, LV_STYLE_BG_COLOR, bg, 0);
	theme_zero_style(b, LV_STYLE_BG_COLOR, ZERO_PRESSED, LV_STATE_PRESSED);
	lv_obj_set_style_radius(b, h / 2, 0);
	lv_obj_set_style_shadow_width(b, 0, 0);
	lv_obj_set_style_border_width(b, 0, 0);
	lv_obj_set_style_pad_all(b, 0, 0);
	lv_obj_set_scrollable(b, false);
	lv_obj_set_style_opa(b, LV_OPA_40, LV_STATE_DISABLED);
	return b;
}

static lv_obj_t *glyph(lv_obj_t *b, const lv_image_dsc_t *src, int scale) {
	lv_obj_t *i = lv_image_create(b);
	lv_image_set_src(i, src);
	lv_image_set_scale(i, scale);
	lv_obj_center(i);
	theme_zero_style(i, LV_STYLE_IMAGE_RECOLOR, ZERO_WHITE, 0);
	lv_obj_set_style_image_recolor_opa(i, LV_OPA_COVER, 0);
	return i;
}

static void tape_layout(const gui_config_t *cfg) {
	int w = cfg->screen_width - 2 * ZERO_MARGIN;
	int top = cfg->top_bar_height + cfg->padding;
	int h = w * 273 / 432;
	int title_y = cfg->screen_height - 344;
	// Under the chevron, which shares the top-right corner with the body: the
	// shell never slides up behind it.
	int first = top + 104;
	int room = title_y - 24 - first;
	if (h > room) {
		h = room;
	}
	if (h < 180) {
		h = 180;
	}
	int y = first + (room - h) / 2;
	if (y < first) {
		y = first;
	}
	/* Reserve the upper-right corner for the existing back button. */
    int dots_top = top + 28;
    lv_obj_set_pos(tape_dots, ZERO_MARGIN + 24, dots_top);
    lv_obj_set_size(tape_dots, w - 96, y - dots_top - 8);
    lv_obj_set_pos(cassette, ZERO_MARGIN, y);
	lv_obj_set_size(cassette, w, h);

	int wx, wy, ww, wh;
	tape_window(w, h, &wx, &wy, &ww, &wh);
	int d = wh - 8;
	if (d > TAPE_REEL_MAX) {
		d = TAPE_REEL_MAX;
	}
	if (d < 72) {
		d = 72;
	}
	int reel_y = wy + wh / 2 - d / 2;
	lv_obj_set_size(reel_l, d, d);
	lv_obj_set_size(reel_r, d, d);
	lv_obj_set_pos(reel_l, wx + ww * 27 / 100 - d / 2, reel_y);
	lv_obj_set_pos(reel_r, wx + ww * 73 / 100 - d / 2, reel_y);
	lv_obj_set_pos(badge, 32, 28);
	lv_obj_set_pos(tape_label, w - 110, h - 70);
}

static void refresh(void) {
	if (!screen || lv_screen_active() != screen || !power_screen_is_on()) {
		return;
	}
	device_state_t state;
	device_state_get(&state);

	const char *name = state.metadata.title;
	if (!name[0]) {
		const char *base = strrchr(state.current_file, '/');
		name = base ? base + 1 : state.current_file;
	}
	caption(title, name[0] ? name : tr("player_no_track_loaded"));
	caption(artist, metadata_shown_artist(&state.metadata));

	const lv_image_dsc_t *mark = state.live && state.status == AUDIO_STATUS_PLAYING ? &icon_stop
									 : state.status == AUDIO_STATUS_PLAYING	  ? &icon_pause
																			  : &icon_play;
	if (lv_image_get_src(play_icon) != mark) {
		lv_image_set_src(play_icon, mark);
	}

	player_aux_refresh(mode, mode_icon, more, more_icon);

	// A radio has no next or previous track to skip to, only the station.
	lv_obj_t *skips[] = {prev, next};
	for (size_t i = 0; i < 2; i++) {
		if (state.current_file[0] && !state.live) {
			lv_obj_remove_state(skips[i], LV_STATE_DISABLED);
		} else {
			lv_obj_add_state(skips[i], LV_STATE_DISABLED);
		}
	}

	// Tape position and the progress bar: a radio has neither.
	int old_pack = tape_pack_pct;
	int total_secs = state.live ? 0 : (int)(state.progress_total_secs + 0.5);
	tape_pack_pct = total_secs > 0 ? (int)(state.progress_current_secs * 100 / state.progress_total_secs) : 0;
	if (tape_pack_pct < 0) {
		tape_pack_pct = 0;
	}
	if (tape_pack_pct > 100) {
		tape_pack_pct = 100;
	}
	if (old_pack != tape_pack_pct) { lv_obj_invalidate(reel_l); lv_obj_invalidate(reel_r); }
	lv_obj_set_hidden(seek, state.live || total_secs <= 0);
	lv_obj_set_hidden(elapsed, state.live);
	if (state.live) {
		caption(total, tr("zero_on_air"));
		lv_obj_set_hidden(live_dot, false);
		lv_obj_set_hidden(live_label, false);
	} else {
		char text[32];
		clock_text(text, sizeof(text), state.progress_current_secs);
		caption(elapsed, text);
		clock_text(text, sizeof(text), state.progress_total_secs);
		caption(total, text);
		lv_obj_set_hidden(live_dot, true);
		lv_obj_set_hidden(live_label, true);
		if (!scrubbing && total_secs > 0) {
			double ratio = state.progress_current_secs / state.progress_total_secs;
			int v = isfinite(ratio) ? (int)(fmax(0, fmin(1, ratio)) * 1000) : 0;
			if (lv_slider_get_value(seek) != v) {
				lv_slider_set_value(seek, v, LV_ANIM_OFF);
			}
		}
	}

	lv_obj_set_hidden(cassette, lyrics_mode);
	lv_obj_set_hidden(tape_dots, lyrics_mode);
	lv_obj_set_hidden(title, lyrics_mode);
	lv_obj_set_hidden(artist, lyrics_mode);
	lv_obj_set_hidden(lyrics_view, !lyrics_mode);
	if (lyrics_mode) {
		lyrics_refresh(&state);
		if (lyrics_offer_pending) {
			bool loaded = false;
			bool words = lyrics_state(&loaded);
			if (loaded) {
				lyrics_offer_pending = false;
				if (!words) {
					player_lyrics_offer_download();
				}
			}
		}
	}
}

static void tick(lv_timer_t *t) {
	(void)t;
	refresh();
}

static void shown(lv_event_t *e) {
	(void)e;
	back_btn_hide_on_screen(screen, true);
	refresh();
	lv_timer_resume(timer);
	lv_timer_resume(spin);
}

static void hidden(lv_event_t *e) {
	(void)e;
	back_btn_hide_on_screen(screen, false);
	scrubbing = false;
	lv_timer_pause(timer);
	lv_timer_pause(spin);
}

void tape_init(gui_config_t *cfg) {
	if (screen) {
		return;
	}
	screen = lv_obj_create(NULL);
	theme_zero_style(screen, LV_STYLE_BG_COLOR, ZERO_BLACK, 0);
	lv_obj_set_style_pad_all(screen, 0, 0);
	lv_obj_set_style_border_width(screen, 0, 0);
	lv_obj_set_scrollable(screen, false);

	int top = cfg->top_bar_height + cfg->padding, w = cfg->screen_width - 48;

	lv_obj_t *back = button(screen, cfg->screen_width - cfg->padding - 56, cfg->top_bar_height + cfg->padding, 56, 56, ZERO_BLACK);
	glyph(back, &icon_chevron_left, 256);
	lv_obj_add_event_cb(back, back_btn_cb, LV_EVENT_CLICKED, NULL);

    tape_dots = lv_obj_create(screen);
    lv_obj_remove_style_all(tape_dots);
    lv_obj_set_style_bg_opa(tape_dots, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollable(tape_dots, false);
    lv_obj_set_clickable(tape_dots, false);
    lv_obj_add_event_cb(tape_dots, tape_dots_draw, LV_EVENT_DRAW_MAIN, NULL);

	// The shell is drawn by hand, so the object itself stays transparent: it
	// only carries the coordinates the drawing and the reels share.
	cassette = lv_obj_create(screen);
	lv_obj_remove_style_all(cassette);
	lv_obj_set_style_bg_opa(cassette, LV_OPA_TRANSP, 0);
	lv_obj_set_scrollable(cassette, false);
	lv_obj_set_clickable(cassette, true);
	// Let the press reach the screen as well, so the swipe-back gesture keeps
	// working over the shell, not only around it.
	lv_obj_add_flag(cassette, LV_OBJ_FLAG_EVENT_BUBBLE);
	lv_obj_add_event_cb(cassette, cassette_draw, LV_EVENT_DRAW_MAIN, NULL);


	reel_l = lv_obj_create(cassette);
	lv_obj_remove_style_all(reel_l);
	lv_obj_set_style_bg_opa(reel_l, LV_OPA_TRANSP, 0);
	lv_obj_set_scrollable(reel_l, false);
	lv_obj_add_event_cb(reel_l, reel_draw, LV_EVENT_DRAW_MAIN, NULL);

	reel_r = lv_obj_create(cassette);
	lv_obj_remove_style_all(reel_r);
	lv_obj_set_style_bg_opa(reel_r, LV_OPA_TRANSP, 0);
	lv_obj_set_scrollable(reel_r, false);
	lv_obj_add_event_cb(reel_r, reel_draw, LV_EVENT_DRAW_MAIN, NULL);

	badge = lv_obj_create(cassette);
	lv_obj_remove_style_all(badge);
	theme_zero_style(badge, LV_STYLE_BG_COLOR, ZERO_RED, 0);
	lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(badge, 5, 0);
	lv_obj_set_size(badge, 22, 22);
	lv_obj_set_scrollable(badge, false);
	lv_obj_t *badge_text = lv_label_create(badge);
	lv_label_set_text(badge_text, "A");
	lv_obj_set_style_text_font(badge_text, &font_ui_16, 0);
	lv_obj_set_style_text_color(badge_text, lv_color_white(), 0);
	lv_obj_center(badge_text);

	tape_label = text(cassette, "C-60", 0, 0, 90, &font_ui_18, ZERO_GREY);
	lv_obj_set_style_text_align(tape_label, LV_TEXT_ALIGN_RIGHT, 0);

	title = text(screen, tr("player_no_track_loaded"), 24, cfg->screen_height - 344, w, &font_ui_36_bold, ZERO_WHITE);
	lv_obj_set_height(title, 76);
	lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
	artist = text(screen, "", 24, cfg->screen_height - 300, w, &font_ui_22, ZERO_GREY);
	lv_obj_set_height(artist, 32);
	lv_label_set_long_mode(artist, LV_LABEL_LONG_DOT);

	seek = lv_slider_create(screen);
	lv_obj_set_pos(seek, 24, cfg->screen_height - 200);
	lv_obj_set_size(seek, w, 4);
	lv_slider_set_range(seek, 0, 1000);
	theme_zero_style(seek, LV_STYLE_BG_COLOR, ZERO_TRACK, LV_PART_MAIN);
	theme_zero_style(seek, LV_STYLE_BG_COLOR, ZERO_RED, LV_PART_INDICATOR);
	theme_zero_style(seek, LV_STYLE_BG_COLOR, ZERO_WHITE, LV_PART_KNOB);
	lv_obj_set_style_pad_all(seek, 5, LV_PART_KNOB);
	lv_obj_set_ext_click_area(seek, 12);
	lv_obj_add_event_cb(seek, seek_cb, LV_EVENT_ALL, NULL);

	elapsed = text(screen, "0:00", 24, cfg->screen_height - 182, 120, &font_ui_18, ZERO_GREY);
	total = text(screen, "0:00", 0, cfg->screen_height - 182, w + 24, &font_ui_18, ZERO_GREY);
	lv_obj_set_style_text_align(total, LV_TEXT_ALIGN_RIGHT, 0);

	live_dot = lv_obj_create(screen);
	lv_obj_remove_style_all(live_dot);
	theme_zero_style(live_dot, LV_STYLE_BG_COLOR, ZERO_RED, 0);
	lv_obj_set_style_bg_opa(live_dot, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(live_dot, LV_RADIUS_CIRCLE, 0);
	lv_obj_set_pos(live_dot, 24, cfg->screen_height - 182);
	lv_obj_set_size(live_dot, 10, 10);
	lv_obj_set_scrollable(live_dot, false);
	live_label = text(screen, tr("zero_live_badge"), 40, cfg->screen_height - 188, 120, &font_ui_18, ZERO_RED);
	lv_obj_set_hidden(live_dot, true);
	lv_obj_set_hidden(live_label, true);

	int cy = cfg->screen_height - 110;
	lv_obj_t *play = button(screen, (cfg->screen_width - 80) / 2, cy - 40, 80, 80, ZERO_BLACK);
	lv_obj_set_style_border_width(play, 2, 0);
	theme_zero_style(play, LV_STYLE_BORDER_COLOR, ZERO_WHITE, 0);
	play_icon = glyph(play, &icon_play, 219);
	theme_zero_style(play_icon, LV_STYLE_IMAGE_RECOLOR, ZERO_WHITE, 0);
	lv_obj_add_event_cb(play, transport, LV_EVENT_CLICKED, NULL);
	prev = button(screen, 104, cy - 28, 56, 56, ZERO_BLACK);
	glyph(prev, &icon_skip_back, 201);
	lv_obj_add_event_cb(prev, transport, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
	next = button(screen, cfg->screen_width - 160, cy - 28, 56, 56, ZERO_BLACK);
	glyph(next, &icon_skip_forward, 201);
	lv_obj_add_event_cb(next, transport, LV_EVENT_CLICKED, (void *)(intptr_t)1);
	mode = button(screen, 24, cy - 24, 48, 48, ZERO_BLACK);
	mode_icon = glyph(mode, &icon_repeat_off, 183);
	lv_obj_add_event_cb(mode, mode_cb, LV_EVENT_CLICKED, NULL);
	more = button(screen, cfg->screen_width - 72, cy - 24, 48, 48, ZERO_BLACK);
	more_icon = glyph(more, &icon_ellipsis_vertical, 183);
	lv_obj_add_event_cb(more, menu_cb, LV_EVENT_CLICKED, NULL);

	// The words take the cassette's place; the transport below stays. The
	// column starts under the chevron, and the chevron is raised above it
	// below, so Back stays reachable over the words.
	int lyrics_h = cfg->screen_height - 224 - (top + 80);
	lyrics_view = lv_obj_create(screen);
	lv_obj_remove_style_all(lyrics_view);
	lv_obj_set_pos(lyrics_view, 24, top + 80);
	lv_obj_set_size(lyrics_view, w, lyrics_h);
	lv_obj_set_scroll_dir(lyrics_view, LV_DIR_VER);
	lv_obj_add_style(lyrics_view, &theme_style_scrollbar, LV_PART_SCROLLBAR);
	lv_obj_set_scrollbar_mode(lyrics_view, LV_SCROLLBAR_MODE_AUTO);
	lv_obj_set_hidden(lyrics_view, true);
	lyrics_body = lv_obj_create(lyrics_view);
	lv_obj_remove_style_all(lyrics_body);
	lv_obj_set_size(lyrics_body, w, 1);
	lv_obj_set_scrollable(lyrics_body, false);
	lv_obj_set_clickable(lyrics_body, true);
	lv_obj_add_event_cb(lyrics_body, lyrics_seek_cb, LV_EVENT_CLICKED, NULL);
	for (int i = 0; i < TAPE_POOL; i++) {
		lyric_indices[i] = -1;
		lyric_rows[i] = text(lyrics_body, "", 0, 0, w, &font_ui_24, ZERO_WHITE);
		lv_label_set_long_mode(lyric_rows[i], LV_LABEL_LONG_WRAP);
		lv_obj_set_style_text_line_space(lyric_rows[i], 6, 0);
		lv_obj_set_clickable(lyric_rows[i], false);
		lv_obj_set_hidden(lyric_rows[i], true);
	}
	lyrics_note = text(lyrics_view, "", 0, 12, w, &font_ui_22, ZERO_GREY);
	lv_label_set_long_mode(lyrics_note, LV_LABEL_LONG_WRAP);
	lv_obj_add_event_cb(lyrics_view, lyrics_scroll, LV_EVENT_SCROLL, NULL);
	lv_obj_add_event_cb(lyrics_view, lyrics_scroll, LV_EVENT_SCROLL_BEGIN, NULL);
	for (int i = 0; i < 2; i++) {
		lv_obj_t *target = i == 0 ? lyrics_view : lyrics_body;
		lv_obj_add_event_cb(target, lyrics_back_release_cb, LV_EVENT_PRESSED, NULL);
		lv_obj_add_event_cb(target, lyrics_back_release_cb, LV_EVENT_PRESSING, NULL);
		lv_obj_add_event_cb(target, lyrics_back_release_cb, LV_EVENT_RELEASED, NULL);
		lv_obj_add_event_cb(target, lyrics_back_release_cb, LV_EVENT_PRESS_LOST, NULL);
	}

	lv_obj_move_foreground(back);
	tape_layout(cfg);

	lv_obj_add_event_cb(screen, cover_swipe_cb, LV_EVENT_PRESSED, NULL);
	lv_obj_add_event_cb(screen, cover_swipe_cb, LV_EVENT_PRESSING, NULL);
	lv_obj_add_event_cb(screen, cover_swipe_cb, LV_EVENT_RELEASED, NULL);
	lv_obj_add_event_cb(screen, cover_swipe_cb, LV_EVENT_PRESS_LOST, NULL);
	switcher_attach_back_gesture(screen);
	switcher_set_back_guard(screen, back_guard);
	switcher_set_back_guard_peek(screen, back_peek);
	theme_register_refresh(theme_refresh);

	long anim_ms = config_get_int("screen", "tape_anim_ms", TAPE_ANIM_MS);
	if (anim_ms < 33) {
		anim_ms = 33;
	}
	if (anim_ms > 66) {
		anim_ms = 66;
	}
	spin_ms = (uint32_t)anim_ms;
	spin = lv_timer_create(spin_tick, spin_ms, NULL);
	lv_timer_pause(spin);
	timer = lv_timer_create(tick, 1000, NULL);
	lv_timer_pause(timer);
	lv_obj_add_event_cb(screen, shown, LV_EVENT_SCREEN_LOADED, NULL);
	lv_obj_add_event_cb(screen, hidden, LV_EVENT_SCREEN_UNLOADED, NULL);
}

bool tape_is_visible(void) { return screen && lv_screen_active() == screen; }

void tape_lyrics_show(void) {
	if (!screen) {
		return;
	}
	lyrics_enter(false);
}

void tape_close(void) {
	if (!screen || lv_screen_active() != screen) {
		return;
	}
	lyrics_mode = false;
	lyrics_offer_pending = false;
	refresh();
	back_btn_cb(NULL);
}

void tape_open(void) {
	if (!screen || lv_screen_active() == screen) {
		return;
	}
	if (player_sheet_is_open()) {
		player_sheet_close(false);
	}
	switch_screen(screen);
}
