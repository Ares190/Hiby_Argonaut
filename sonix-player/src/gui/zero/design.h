#ifndef SONIX_ZERO_DESIGN_H
#define SONIX_ZERO_DESIGN_H

/* Shared by the device widgets and the standalone macOS UI preview.
 * No image buffers, heap allocations, animation or audio dependencies. */
#include <stdint.h>
#define ZERO_BLACK 0x000000
#define ZERO_SURFACE 0x141414
#define ZERO_PRESSED 0x242424
#define ZERO_WHITE 0xF2F2F2
#define ZERO_GREY 0x969696
#define ZERO_RED 0xE53935
#define ZERO_BORDER 0x282828
#define ZERO_TRACK 0x383838
#define ZERO_INVERSE_PRESSED 0xDADADA
#define ZERO_MARGIN 24
#define ZERO_GAP 12
#define ZERO_HEADER 152
#define ZERO_FOOTER 88
#define ZERO_MUSIC_TILE_H 156
#define ZERO_ICON_MUSIC_BASE 16
#define ZERO_ICON_SEARCH 26
#define ZERO_ICON_DOWN 27
#define ZERO_ICON_PLAY 28
#define ZERO_ICON_SORT 29
#define ZERO_ART_LIBRARY 9
#define ZERO_ART_SPLASH 64
#define ZERO_ICON_SYSTEM_BASE 32

typedef struct { int x, y, w, h; } zero_rect_t;
typedef void (*zero_dot_fn)(void *ctx, int x, int y, int diameter, uint32_t color);
typedef void (*zero_line_fn)(void *ctx, int x1, int y1, int x2, int y2, int width, uint32_t color);
typedef struct { void *ctx; zero_dot_fn dot; zero_line_fn line; } zero_ink_t;
zero_rect_t zero_tile_rect(int width, int height, int top, int index);
void zero_dot_text(const zero_ink_t *ink, int x, int y, const char *text, int pitch, uint32_t color);
void zero_icon(const zero_ink_t *ink, int index, int x, int y, uint32_t color);
int zero_menu_mode(const char *tag);
void zero_splash_graphic(const zero_ink_t *ink, int width, int height);
void zero_record(const zero_ink_t *ink, int cx, int cy, int radius);
#endif
