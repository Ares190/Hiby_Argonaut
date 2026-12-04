/* Native, UI-only review harness, not an emulation of the Linux audio system.
 * Shares geometry, dot alphabet and vector graphics with the device UI. */
#include <SDL.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include "src/gui/zero/design.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static SDL_Renderer *renderer;
static FT_Face face;
static bool classic, player, playing, demo=true;
static uint32_t bg(void) {return classic?0x242424:ZERO_BLACK;}
static uint32_t accent(void) {return classic?0x3584E4:ZERO_RED;}
static void color(uint32_t c) {SDL_SetRenderDrawColor(renderer,c>>16,(c>>8)&255,c&255,255);}
static void rect(int x,int y,int w,int h,uint32_t c) {color(c);SDL_Rect r={x,y,w,h};SDL_RenderFillRect(renderer,&r);}
static void dot(void *ctx,int x,int y,int d,uint32_t c) {
 (void)ctx; color(c); double rad=d/2.0;
 for(int row=0;row<d;row++) {double dy=row+0.5-rad;int dx=(int)sqrt(rad*rad-dy*dy);SDL_RenderDrawLine(renderer,x+(int)rad-dx,y+row,x+(int)rad+dx-1,y+row);}
}
static void line(void *ctx,int x1,int y1,int x2,int y2,int w,uint32_t c) {
 (void)ctx; color(c); for(int i=0;i<w;i++) SDL_RenderDrawLine(renderer,x1+i,y1,x2+i,y2);
}
static zero_ink_t ink={NULL,dot,line};
static void roundrect(int x,int y,int w,int h,int r,uint32_t c) {
 rect(x+r,y,w-2*r,h,c);rect(x,y+r,w,h-2*r,c);
 dot(NULL,x,y,2*r,c);dot(NULL,x+w-2*r,y,2*r,c);dot(NULL,x,y+h-2*r,2*r,c);dot(NULL,x+w-2*r,y+h-2*r,2*r,c);
}
static void text(const char *s,int x,int y,int size,uint32_t c) {
 FT_Set_Pixel_Sizes(face,0,size);
 for(;*s;s++) {
  if(FT_Load_Char(face,(unsigned char)*s,FT_LOAD_RENDER)) continue;
  FT_GlyphSlot g=face->glyph;
  for(unsigned r=0;r<g->bitmap.rows;r++) for(unsigned col=0;col<g->bitmap.width;col++) {
   unsigned char a=g->bitmap.buffer[r*g->bitmap.pitch+col]; if(!a)continue;
   SDL_SetRenderDrawColor(renderer,c>>16,(c>>8)&255,c&255,a);
   SDL_RenderDrawPoint(renderer,x+g->bitmap_left+col,y+size-g->bitmap_top+r);
  }
  x+=g->advance.x>>6;
 }
}
static void play_mark(int cx,int cy,int size,uint32_t c) {
 if(playing) {roundrect(cx-11,cy-13,7,26,2,c);roundrect(cx+4,cy-13,7,26,2,c);return;}
 color(c);for(int x=0;x<size;x++) {int h=(size-x)*3/4; SDL_RenderDrawLine(renderer,cx-size/3+x,cy-h,cx-size/3+x,cy+h);}
}
static void status(void) {
 text("10:08",24,9,16,ZERO_WHITE); text("86%",388,9,16,ZERO_GREY);
 roundrect(434,14,20,11,3,ZERO_GREY);rect(437,17,13,5,ZERO_WHITE);rect(455,17,2,5,ZERO_GREY);
}
static void home(void) {
 status();
 if(classic) {text("Sonix Player",24,61,32,ZERO_WHITE);text("CLASSIC / DARK",24,151,14,ZERO_GREY);}
 else {text("--°",24,64,28,ZERO_WHITE);text("Lyubertsy",24,104,24,ZERO_WHITE);text("Connect Wi-Fi",24,145,16,ZERO_GREY);}
 const char *names[]={"Music","Playlists","Wireless","Audiobooks","More","Settings"};
 for(int i=0;i<6;i++) {
  zero_rect_t r=zero_tile_rect(480,800,44,i);
  roundrect(r.x,r.y,r.w,r.h,18,0x282828);roundrect(r.x+1,r.y+1,r.w-2,r.h-2,17,classic?0x303030:ZERO_SURFACE);
  zero_icon(&ink,i==1?ZERO_ICON_MUSIC_BASE+8:i,r.x+22,r.y+18,ZERO_WHITE);
  text(names[i],r.x+18,r.y+r.h-48,24,ZERO_WHITE);
  char n[4];snprintf(n,sizeof(n),"%02d",i+1);text(n,r.x+r.w-44,r.y+14,14,ZERO_GREY);
 }
 roundrect(24,700,432,76,38,ZERO_WHITE);text("Now Playing",52,722,24,ZERO_BLACK);
 bool was=playing;playing=false;play_mark(416,738,18,accent());playing=was;
}
static void now_playing(void) {
 zero_record(&ink,240,240,188);
 /* Same full-width cover / 320px controls geometry as the R1 standard layout. */
 text("<",26,24,32,ZERO_WHITE);
 text(demo?"Nightcall":"No track loaded",24,514,26,ZERO_WHITE);
 text(demo?"Kavinsky":"",24,549,24,ZERO_GREY);
 text(demo?"FLAC":"",400,552,18,ZERO_GREY);
 text("*",415,508,28,ZERO_GREY);
 roundrect(24,606,432,4,2,0x4B4B4B);
 if(demo){roundrect(24,606,174,4,2,accent());dot(NULL,190,600,16,accent());}
 text(demo?"1:42":"0:00",24,628,22,ZERO_WHITE);
 text(demo?"4 / 12":"",221,630,18,ZERO_GREY);
 text(demo?"4:18":"0:00",409,628,22,ZERO_WHITE);
 dot(NULL,198,690,84,classic?ZERO_WHITE:ZERO_RED);play_mark(240,732,24,classic?accent():ZERO_WHITE);
 line(NULL,137,719,137,745,3,ZERO_WHITE);line(NULL,343,719,343,745,3,ZERO_WHITE);
 for(int j=0;j<20;j++){line(NULL,143+j,732-j*2/3,143+j,732+j*2/3,1,ZERO_WHITE);line(NULL,337-j,732-j*2/3,337-j,732+j*2/3,1,ZERO_WHITE);}
 line(NULL,34,724,58,724,2,ZERO_GREY);line(NULL,58,724,58,742,2,ZERO_GREY);
 line(NULL,58,742,34,742,2,ZERO_GREY);line(NULL,34,742,34,730,2,ZERO_GREY);
 line(NULL,52,719,58,724,2,ZERO_GREY);line(NULL,52,729,58,724,2,ZERO_GREY);
 for(int j=0;j<3;j++)dot(NULL,425,720+j*9,4,ZERO_GREY);
}
static void render(void) {color(bg());SDL_RenderClear(renderer);if(player)now_playing();else home();SDL_RenderPresent(renderer);}
static void snapshot(SDL_Surface *surface,const char *dir,const char *name) {
 char path[2048];snprintf(path,sizeof(path),"%s/%s.bmp",dir,name); render();
 if(SDL_SaveBMP(surface,path)!=0){fprintf(stderr,"%s\n",SDL_GetError());exit(1);}printf("%s\n",path);
}
int main(int argc,char **argv) {
 const char *shots=NULL;
 for(int i=1;i<argc;i++) {
  if(!strcmp(argv[i],"--screenshots") && i+1<argc)shots=argv[++i];
  else if(!strcmp(argv[i],"--empty"))demo=false;
  else if(!strcmp(argv[i],"--player"))player=true;
  else if(!strcmp(argv[i],"--classic"))classic=true;
  else {fprintf(stderr,"Usage: %s [--player] [--empty] [--classic] [--screenshots DIR]\n",argv[0]);return 2;}
 }
 if(SDL_Init(shots?SDL_INIT_TIMER:SDL_INIT_VIDEO)!=0){fprintf(stderr,"SDL: %s\n",SDL_GetError());return 1;}
 FT_Library ft;if(FT_Init_FreeType(&ft))return 1;
 if(FT_New_Face(ft,"assets/fonts/default.otf",0,&face)){
  char fontpath[4096];char *base=SDL_GetBasePath();
  if(!base)return 1;
  snprintf(fontpath,sizeof(fontpath),"%s../../../../assets/fonts/default.otf",base);SDL_free(base);
  if(FT_New_Face(ft,fontpath,0,&face)){fputs("Cannot open bundled UI font\n",stderr);return 1;}
 }
 SDL_Surface *surface=NULL;SDL_Window *window=NULL;
 if(shots) {surface=SDL_CreateRGBSurfaceWithFormat(0,480,800,32,SDL_PIXELFORMAT_ARGB8888);if(surface)renderer=SDL_CreateSoftwareRenderer(surface);}
 else {window=SDL_CreateWindow("SONIX ZERO - UI preview (demo data, no audio) | 1 Home  2 Player  T Theme  Space Play",SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED,480,800,SDL_WINDOW_SHOWN);if(window)renderer=SDL_CreateRenderer(window,-1,SDL_RENDERER_SOFTWARE);}
 if(!renderer){fprintf(stderr,"SDL: %s\n",SDL_GetError());return 1;}
 SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
 if(shots){classic=false;player=false;snapshot(surface,shots,"home");player=true;demo=true;snapshot(surface,shots,"player-demo");demo=false;snapshot(surface,shots,"player-empty");}
 else {bool running=true;render();SDL_Event e;while(running && SDL_WaitEvent(&e)){
  if(e.type==SDL_QUIT)running=false;
  if(e.type==SDL_KEYDOWN){switch(e.key.keysym.sym){case SDLK_ESCAPE:running=false;break;case SDLK_1:player=false;break;case SDLK_2:player=true;break;case SDLK_t:classic=!classic;break;case SDLK_SPACE:playing=!playing;break;default:break;}}
  if(e.type==SDL_MOUSEBUTTONUP){int x=e.button.x,y=e.button.y;if(!player){if(y>=700)player=true;else if(x>=246 && y>=522 && y<675)classic=!classic;}else if(y<90 && x<90)player=false;else if(y>=690 && x>=198 && x<=282)playing=!playing;}
  render();}}
 SDL_DestroyRenderer(renderer);if(surface)SDL_FreeSurface(surface);if(window)SDL_DestroyWindow(window);FT_Done_Face(face);FT_Done_FreeType(ft);SDL_Quit();return 0;
}
