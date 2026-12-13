#ifndef THEME_H
#define THEME_H

#include <stdbool.h>

#include "lvgl/lvgl.h"

// The handful of colours the whole UI is built from. Two presets (dark and
// light) live in theme.c; everything on screen pulls from the active one.
typedef struct {
	lv_color_t screen_bg;	   // page background
	lv_color_t surface;		   // list rows, cards
	lv_color_t surface_pressed; // the same, while a finger is on it
	lv_color_t panel;		   // status bar and the player's control block
	lv_color_t cover_bg;	   // behind the artwork, when a track has none
	lv_color_t text_primary;
	lv_color_t text_secondary;
	lv_color_t accent;		   // the blue used for active things
	bool dark;
} theme_palette_t;

// Shared styles. Widgets add these instead of setting colours themselves,
// which is what makes switching themes a one-liner: update the style, LVGL
// repaints everything using it.
extern lv_style_t theme_style_screen;
extern lv_style_t theme_style_panel;
extern lv_style_t theme_style_card;
extern lv_style_t theme_style_card_pressed;
extern lv_style_t theme_style_text;
extern lv_style_t theme_style_text_dim;
extern lv_style_t theme_style_icon;
extern lv_style_t theme_style_icon_accent; // the same, but in the theme colour
extern lv_style_t theme_style_switch;
extern lv_style_t theme_style_switch_checked; // image_recolor for monochrome icons

// A plain accent-coloured fill. Anything that has to follow the accent colour
// without the page repainting it adds this instead of setting the colour by
// hand: the sliders' filled part, the pill buttons. A hand-set colour is a
// snapshot -- it keeps whichever accent was live when the page was built, and
// does not follow a later change.
extern lv_style_t theme_style_accent_bg;

// The unfilled part of a slider's track: the secondary text colour at low
// opacity, which reads as a quiet groove on both palettes.
extern lv_style_t theme_style_slider_track;

// Anything that can't be expressed as a style -- an icon recoloured at runtime,
// the blurred artwork behind the controls -- registers a callback here and gets
// called after every switch.
typedef void (*theme_refresh_cb_t)(void);
void theme_register_refresh(theme_refresh_cb_t cb);

// The ring that tells a slider's knob from what is behind it. In the dark
// theme a hairline of black is plenty; in the light one the cards are nearly
// white too, so a white knob needs a real grey outline not to vanish into
// them. Call it when the slider is built and from the page's theme-refresh
// callback -- the colour depends on the theme in force.
void theme_apply_slider_knob(lv_obj_t *slider);

// Builds the shared styles. Call once, before any screen is created.
void theme_init(void);

// Shared geometry for cards/controls. Classic keeps each original radius;
// ZERO uses quiet outlines and larger corners. No per-widget refresh timers.
void theme_card_shape(lv_obj_t *obj, int classic_radius);
void theme_control_shape(lv_obj_t *obj, int classic_radius);
extern lv_style_t theme_style_scrollbar;
extern lv_style_t theme_style_knob_shadow;

// Call with the page about to be put on screen. A theme, accent or tint change
// walks only the page the user is looking at; this is what walks a page that
// was hidden when the palette moved, and does nothing when it was not.
void theme_notify_screen_shown(lv_obj_t *screen);

const theme_palette_t *theme(void);
bool theme_is_dark(void);

// Switches between the two presets and repaints the UI.
void theme_toggle(void);

// Independent skin; Classic retains its own dark/light/accent/tint settings.
bool theme_is_zero(void);
void theme_set_zero(bool enabled);

// The accent colour, chosen from a fixed set of presets (Appearance > Accent
// colour): 0 blue (default), 1 orange, 2 yellow, 3 green, 4 purple, 5 pink.
// Applies to both dark and light palettes, persists in the config.
// ZERO uses five accents; Classic retains its six original presets.
int theme_accent_count(void);
// Role colours and shared styles for the custom vector screens.
lv_color_t theme_zero_color(uint32_t role);
void theme_zero_style(lv_obj_t *obj, lv_style_prop_t prop, uint32_t role, lv_style_selector_t selector);

#define THEME_ACCENT_COUNT 6
lv_color_t theme_accent_preset(int index);
int theme_get_accent(void);
void theme_set_accent(int index);

// Picks a specific theme rather than flipping; no-op when already active.
void theme_set_dark(bool dark);

// The dynamic tint (Appearance > Dynamic tint): the neutral colours --
// backgrounds, cards, the status bar -- borrow the accent's hue, the way
// Material You colours a system from one seed. Each colour keeps its brightest
// channel, so a tinted surface stays at the level the preset put it at instead
// of drifting towards the accent's own; text and the monochrome icons are left
// alone entirely. Off by default, persists in the config.
bool theme_dynamic_tint(void);
void theme_set_dynamic_tint(bool on);

#endif // THEME_H
