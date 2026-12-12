#include "design.h"
#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

/* Original 5x7 dot alphabet. Display headings only; normal UI fonts retain
 * full Cyrillic/CJK/Arabic support for menus and music metadata. */
static const uint8_t alphabet[26][7] = {
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
 {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
 {14,17,16,23,17,17,14},{17,17,17,31,17,17,17},{31,4,4,4,4,4,31},
 {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
 {17,27,21,21,17,17,17},{17,25,25,21,19,19,17},{14,17,17,17,17,17,14},
 {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
 {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
 {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31}
};
zero_rect_t zero_tile_rect(int width, int height, int top, int index) {
 int w = (width - 2*ZERO_MARGIN - ZERO_GAP)/2;
 int h = (height-top-ZERO_HEADER-ZERO_FOOTER-3*ZERO_GAP-ZERO_MARGIN)/3;
 return (zero_rect_t){ZERO_MARGIN+(index%2)*(w+ZERO_GAP), top+ZERO_HEADER+(index/2)*(h+ZERO_GAP),w,h};
}
void zero_dot_text(const zero_ink_t *ink,int x,int y,const char *s,int p,uint32_t color) {
 for (;*s;s++,x+=6*p) {
  int c=toupper((unsigned char)*s)-'A';
  if(c<0 || c>=26) continue;
  for(int r=0;r<7;r++) for(int col=0;col<5;col++)
   if(alphabet[c][r] & (16>>col)) ink->dot(ink->ctx,x+col*p,y+r*p,p>3?p-2:2,color);
 }
}
#define LINE(a,b,c,d) ink->line(ink->ctx,x+(a),y+(b),x+(c),y+(d),2,color)
void zero_icon(const zero_ink_t *ink,int i,int x,int y,uint32_t color) {
 switch(i) {
 case 0: LINE(14,32,14,5); LINE(14,5,34,1); LINE(34,1,34,27);
  ink->dot(ink->ctx,x+8,y+30,10,color); ink->dot(ink->ctx,x+28,y+25,10,color); break;
 case 1: for(int k=0;k<5;k++) { int h=8+(k%3)*9; LINE(k*8,20-h/2,k*8,20+h/2); } break;
 case 2: LINE(18,0,18,40); LINE(18,0,34,12); LINE(34,12,4,32); LINE(4,8,34,30); LINE(34,30,18,40); break;
 case 3: LINE(1,5,18,9); LINE(18,9,36,5); LINE(1,5,1,33); LINE(1,33,18,37); LINE(18,37,36,33); LINE(36,33,36,5); LINE(18,9,18,37); break;
 case 4: for(int r=0;r<2;r++) for(int c=0;c<2;c++) ink->dot(ink->ctx,x+c*22+3,y+r*22+3,10,color); break;
 case 5: for(int r=0;r<3;r++) {LINE(0,r*13+6,38,r*13+6); ink->dot(ink->ctx,x+(r==1?28:10),y+r*13+2,8,color);} break;
 case ZERO_ICON_MUSIC_BASE: /* all tracks */
  for(int r=0;r<3;r++) { ink->dot(ink->ctx,x,y+r*13+3,4,color); LINE(11,r*13+5,38,r*13+5); } break;
 case ZERO_ICON_MUSIC_BASE+1: /* album: sleeve and concentric grooves */
  LINE(1,1,39,1); LINE(39,1,39,39); LINE(39,39,1,39); LINE(1,39,1,1);
  for(int j=0;j<20;j++) { double a=j*6.28318530718/20;
   ink->dot(ink->ctx,x+19+(int)(cos(a)*12),y+19+(int)(sin(a)*12),2,color); }
  ink->dot(ink->ctx,x+17,y+17,6,color); break;
 case ZERO_ICON_MUSIC_BASE+2: /* performer */
  for(int j=0;j<20;j++) { double a=j*6.28318530718/20;
   ink->dot(ink->ctx,x+19+(int)(cos(a)*8),y+10+(int)(sin(a)*8),2,color); }
  LINE(4,38,4,30); LINE(4,30,12,24); LINE(12,24,28,24); LINE(28,24,36,30); LINE(36,30,36,38); LINE(4,38,36,38); break;
 case ZERO_ICON_MUSIC_BASE+3: /* album artists */
  zero_icon(ink,ZERO_ICON_MUSIC_BASE+2,x+7,y,color);
  LINE(2,12,2,23); LINE(2,23,9,23); LINE(0,38,0,31); LINE(0,31,6,27); break;
 case ZERO_ICON_MUSIC_BASE+4: /* genres: tag */
  LINE(0,3,22,3); LINE(22,3,39,20); LINE(39,20,20,39); LINE(20,39,0,19); LINE(0,19,0,3);
  ink->dot(ink->ctx,x+7,y+10,5,color); break;
 case ZERO_ICON_MUSIC_BASE+5: /* year: calendar */
  LINE(2,7,38,7); LINE(38,7,38,38); LINE(38,38,2,38); LINE(2,38,2,7); LINE(2,16,38,16);
  LINE(11,1,11,11); LINE(29,1,29,11);
  for(int r=0;r<2;r++) for(int c=0;c<3;c++) ink->dot(ink->ctx,x+9+c*10,y+23+r*9,3,color); break;
 case ZERO_ICON_MUSIC_BASE+6: /* favourite: angular heart */
  LINE(20,38,2,19); LINE(2,19,2,9); LINE(2,9,10,2); LINE(10,2,20,11);
  LINE(20,11,30,2); LINE(30,2,38,9); LINE(38,9,38,19); LINE(38,19,20,38); break;
 case ZERO_ICON_MUSIC_BASE+7: /* most played: rising bars */
  LINE(2,38,38,38); LINE(7,31,7,24); LINE(19,31,19,15); LINE(31,31,31,5);
  LINE(22,5,31,5); LINE(31,5,31,14); break;
 case ZERO_ICON_MUSIC_BASE+8: /* playlist */
  LINE(0,4,34,4); LINE(0,16,25,16); LINE(0,28,17,28); LINE(29,36,29,19); LINE(29,19,39,16);
  ink->dot(ink->ctx,x+21,y+32,9,color); break;
 case ZERO_ICON_MUSIC_BASE+9: /* folder */
  LINE(0,10,0,36); LINE(0,36,40,36); LINE(40,36,40,10); LINE(40,10,0,10);
  LINE(0,10,0,3); LINE(0,3,15,3); LINE(15,3,23,10); break;
 case ZERO_ICON_SEARCH:
  for(int j=0;j<28;j++) { double a=j*6.28318530718/28;
   ink->dot(ink->ctx,x+15+(int)(cos(a)*13),y+15+(int)(sin(a)*13),2,color); }
  LINE(25,25,39,39); break;
 case ZERO_ICON_DOWN: LINE(6,12,20,26); LINE(20,26,34,12); break;
 case ZERO_ICON_PLAY: /* play: the one triangle every player has */
  LINE(12,5,12,35); LINE(12,5,34,20); LINE(34,20,12,35); break;
 case ZERO_ICON_SORT: /* sort: two arrows, one each way, as the lists run */
  LINE(12,32,12,10); LINE(6,17,12,9); LINE(18,17,12,9);
  LINE(28,8,28,30); LINE(22,23,28,31); LINE(34,23,28,31); break;
 case 32: /* Wi-Fi */
  for(int r=12;r<=30;r+=9) for(int j=0;j<=18;j++) {
   double a=3.8+j*1.82/18;
   ink->dot(ink->ctx,x+20+(int)(cos(a)*r),y+36+(int)(sin(a)*r),2,color);
  }
  ink->dot(ink->ctx,x+18,y+32,5,color); break;
 case 33: /* AirPlay */
  LINE(1,1,39,1);LINE(39,1,39,27);LINE(39,27,30,27);LINE(1,1,1,27);LINE(1,27,10,27);
  LINE(9,39,20,25);LINE(20,25,31,39);LINE(31,39,9,39);break;
 case 34: /* transfer */
  LINE(1,11,37,11);LINE(28,2,37,11);LINE(28,20,37,11);
  LINE(39,30,3,30);LINE(12,21,3,30);LINE(12,39,3,30);break;
 case 35: /* link */
  LINE(1,22,12,11);LINE(12,11,22,11);LINE(22,11,28,17);LINE(28,17,28,26);
  LINE(12,14,12,23);LINE(12,23,18,29);LINE(18,29,28,29);LINE(28,29,39,18);
  LINE(12,23,28,17);break;
 case 36: /* DLNA */
  LINE(0,0,38,0);LINE(38,0,38,28);LINE(38,28,22,28);LINE(0,0,0,12);
  LINE(31,28,31,36);LINE(23,36,39,36);
  for(int r=10;r<=27;r+=8) for(int j=0;j<12;j++) {double a=-1.57+j*1.57/11;ink->dot(ink->ctx,x+(int)(cos(a)*r),y+39+(int)(sin(a)*r),2,color);}
  ink->dot(ink->ctx,x,y+35,5,color);break;
 case 37: /* Tidal's service tile, original geometric shorthand */
  for(int r=0;r<2;r++) for(int c=0;c<3;c++) {int xx=c*13+(r?7:0),yy=r*14+4;LINE(xx,yy+5,xx+5,yy);LINE(xx+5,yy,xx+10,yy+5);LINE(xx+10,yy+5,xx+5,yy+10);LINE(xx+5,yy+10,xx,yy+5);}break;
 case 38: /* Qobuz: record */
  for(int j=0;j<32;j++){double a=j*6.28318530718/32;ink->dot(ink->ctx,x+19+(int)(cos(a)*17),y+19+(int)(sin(a)*17),2,color);}
  ink->dot(ink->ctx,x+15,y+15,8,color);LINE(27,30,39,40);break;
 case 39: /* radio */
  LINE(2,12,38,12);LINE(38,12,38,38);LINE(38,38,2,38);LINE(2,38,2,12);LINE(6,12,29,0);
  for(int r=0;r<3;r++) for(int c=0;c<3;c++) ink->dot(ink->ctx,x+8+c*5,y+20+r*5,2,color);
  LINE(28,21,34,21);ink->dot(ink->ctx,x+28,y+28,5,color);break;
 case 40: /* podcast */
  LINE(14,3,26,3);LINE(14,3,14,24);LINE(26,3,26,24);LINE(14,24,26,24);
  LINE(6,18,6,26);LINE(6,26,14,32);LINE(14,32,26,32);LINE(26,32,34,26);LINE(34,26,34,18);LINE(20,32,20,39);LINE(12,39,28,39);break;
 case 41: /* DAC / USB */
  LINE(10,12,30,12);LINE(10,12,10,31);LINE(30,12,30,31);LINE(10,31,30,31);
  LINE(16,3,16,12);LINE(24,3,24,12);LINE(20,31,20,40);break;
 case 42: /* game console */
  LINE(4,1,36,1);LINE(36,1,36,39);LINE(36,39,4,39);LINE(4,39,4,1);
  LINE(10,7,30,7);LINE(30,7,30,22);LINE(30,22,10,22);LINE(10,22,10,7);
  LINE(10,31,20,31);LINE(15,26,15,36);ink->dot(ink->ctx,x+27,y+29,4,color);break;
 case 43: /* bird */
  LINE(2,23,14,23);LINE(14,23,14,10);LINE(14,10,29,10);LINE(29,10,35,16);LINE(35,16,40,19);LINE(40,19,30,23);
  LINE(30,23,26,31);LINE(26,31,10,31);LINE(10,31,2,23);LINE(7,17,15,23);ink->dot(ink->ctx,x+25,y+14,3,color);break;
 case 44: /* metronome */
  LINE(5,38,17,2);LINE(17,2,23,2);LINE(23,2,35,38);LINE(35,38,5,38);
  LINE(20,32,32,10);ink->dot(ink->ctx,x+27,y+12,5,color);LINE(12,32,28,32);break;
 case 45: zero_icon(ink,3,x,y,color);break;
 case 46: /* resume book */
  zero_icon(ink,3,x,y,color);LINE(15,17,24,22);LINE(24,22,15,27);LINE(15,27,15,17);break;
 case 47: /* series */
  LINE(0,4,32,4);LINE(0,4,0,32);LINE(0,32,32,32);LINE(32,32,32,4);
  LINE(7,11,39,11);LINE(39,11,39,39);LINE(39,39,7,39);LINE(7,39,7,11);break;
 case 48: /* Subsonic: self-hosted server rack */
  LINE(1,4,39,4);LINE(1,4,1,18);LINE(1,18,39,18);LINE(39,18,39,4);
  LINE(1,24,39,24);LINE(1,24,1,38);LINE(1,38,39,38);LINE(39,38,39,24);
  ink->dot(ink->ctx,x+7,y+8,5,color);ink->dot(ink->ctx,x+7,y+28,5,color);
  LINE(23,8,30,8);LINE(23,13,27,13);LINE(23,28,30,28);LINE(23,33,27,33);break;


 }
}
#undef LINE
void zero_record(const zero_ink_t *ink,int cx,int cy,int radius) {
 for(int r=radius;r>radius/3;r-=12) {
  int n=(int)(r*0.65);
  for(int j=0;j<n;j++) {
   double a=j*6.28318530718/n;
   ink->dot(ink->ctx,cx+(int)(cos(a)*r),cy+(int)(sin(a)*r),2,0x555555);
  }
 }
 ink->dot(ink->ctx,cx-22,cy-22,44,ZERO_RED);
 ink->dot(ink->ctx,cx-4,cy-4,8,ZERO_BLACK);
}

int zero_menu_mode(const char *tag) {
 static const struct {const char *name;int mode;} map[]={
  {"music",0},{"streaming",1},{"wireless",2},{"audiobooks",3},{"settings",5},{"more",4},
  {"music_all_tracks",16},{"albums",17},{"artists",18},{"music_album_artists",19},
  {"music_genres",20},{"music_year",21},{"favourites",22},{"music_most_played",23},{"playlists",24},{"music_browse",25},
  {"wi_fi",32},{"bluetooth",2},{"airplay",33},{"transfer",34},{"sonixlink",35},{"dlna",36},
  {"tidal",37},{"qobuz",38},{"radio",39},{"podcasts",40},
  {"subsonic",48},{"search",26},{"favourite_tracks",22},{"favourite_albums",17},{"favourite_artists",18},
  {"recently_added",21},{"new_playlist",24},{"random_songs",16},{"downloaded_music",25},{"downloads",27},
  {"wi_fi_settings",32},{"sign_in",35},{"genres",20},
  {"dac",41},{"gearboy",42},{"flappy_bird",43},{"metronome",44},{"books",45},{"file_explorer",25},
  {"audiobook_library",45},{"audiobook_series",47},{"audiobook_authors",18},{"audiobook_continue",46}
 };
 if(tag) for(size_t i=0;i<sizeof(map)/sizeof(map[0]);i++) if(!strcmp(tag,map[i].name)) return map[i].mode;
 return 4;
}
void zero_splash_graphic(const zero_ink_t *ink,int width,int height) {
 int pitch=width/54;if(pitch<5)pitch=5;
 int logo_y=height*31/100;
 zero_dot_text(ink,(width-23*pitch)/2,logo_y,"JUST",pitch,ZERO_WHITE);
 zero_dot_text(ink,(width-35*pitch)/2,logo_y+10*pitch,"LISTEN",pitch,ZERO_WHITE);
 int cx=width/2,cy=height*63/100,r=width*11/100;
 for(int j=0;j<48;j++) {
  if(j==0 || j==1 || j==17 || j==18 || j==33) continue;
  double a=j*6.28318530718/48;
  ink->dot(ink->ctx,cx+(int)(cos(a)*r),cy+(int)(sin(a)*r),3,ZERO_RED);
 }
 ink->dot(ink->ctx,cx-6,cy-6,12,ZERO_RED);
}
