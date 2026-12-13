#!/usr/bin/env python3
"""Build the original SONIX ZERO heading font: Latin/Cyrillic, 5x7 dot cells."""
from pathlib import Path
import re
root=Path(__file__).resolve().parents[1]
s=(root/'sonix-player/src/gui/zero/design.c').read_text()
latin=[list(map(int,re.findall(r'\d+',v))) for v in re.findall(r'\{([\d,]+)\}',s.split('alphabet[26][7] = {')[1].split('};')[0])]
ru=[ # А..Я; compact, original 5x7 display glyphs
[14,17,17,31,17,17,17],[31,16,16,30,17,17,30],[30,17,17,30,17,17,30],[31,16,16,16,16,16,16],
[6,10,10,10,10,31,17],[31,16,16,30,16,16,31],[21,21,14,4,14,21,21],[14,17,1,6,1,17,14],
[17,17,19,21,25,17,17],[10,4,17,19,21,25,17],[17,18,20,24,20,18,17],[7,9,9,9,9,9,17],
[17,27,21,21,17,17,17],[17,17,17,31,17,17,17],[14,17,17,17,17,17,14],[31,17,17,17,17,17,17],
[30,17,17,30,16,16,16],[15,16,16,16,16,16,15],[31,4,4,4,4,4,4],[17,17,17,15,1,17,14],
[4,14,21,21,21,14,4],[17,17,10,4,10,17,17],[17,17,17,17,17,31,1],[17,17,17,15,1,1,1],
[21,21,21,21,21,21,31],[21,21,21,21,21,31,1],[24,8,8,14,9,9,14],[17,17,17,25,21,21,25],
[16,16,16,30,17,17,30],[14,17,1,7,1,17,14],[18,21,21,29,21,21,18],[15,17,17,15,5,9,17]]

# --- minusculas y acentuadas ---------------------------------------------
# Las minusculas van a su propia altura, mas bajas que las mayusculas. Las
# acentuadas llevan una fila mas para la marca, igual que la Й lleva la breve.
def _bits(rows):
 return [sum((1 << (4 - c)) for c, ch in enumerate(r) if ch == '#') for r in rows]

lowercase = {
 97:['.....','.....','.###.','....#','.####','#...#','.####'],
 98:['#....','#....','###..','#...#','#...#','#...#','###..'],
 99:['.....','.....','.###.','#....','#....','#....','.###.'],
 100:['....#','....#','.####','#...#','#...#','#...#','.####'],
 101:['.....','.....','.###.','#...#','#####','#....','.###.'],
 102:['..##.','.#...','####.','.#...','.#...','.#...','.#...'],
 103:['.....','.....','.####','#...#','#...#','.####','....#'],
 104:['#....','#....','###..','#...#','#...#','#...#','#...#'],
 105:['..#..','.....','..#..','..#..','..#..','..#..','..#..'],
 106:['...#.','.....','...#.','...#.','...#.','...#.','###..'],
 107:['#....','#....','#..#.','#.#..','##...','#.#..','#..#.'],
 108:['##...','.#...','.#...','.#...','.#...','.#...','.###.'],
 109:['.....','.....','##.#.','#.#.#','#.#.#','#.#.#','#.#.#'],
 110:['.....','.....','###..','#...#','#...#','#...#','#...#'],
 111:['.....','.....','.###.','#...#','#...#','#...#','.###.'],
 112:['.....','.....','###..','#...#','#...#','###..','#....'],
 113:['.....','.....','.####','#...#','#...#','.####','....#'],
 114:['.....','.....','#.###','##...','#....','#....','#....'],
 115:['.....','.....','.####','#....','.###.','....#','####.'],
 116:['.....','..#..','#####','..#..','..#..','..#..','.###.'],
 117:['.....','.....','#...#','#...#','#...#','#...#','.####'],
 118:['.....','.....','#...#','#...#','#...#','.#.#.','..#..'],
 119:['.....','.....','#...#','#...#','#.#.#','#.#.#','.#.#.'],
 120:['.....','.....','#...#','.#.#.','..#..','.#.#.','#...#'],
 121:['.....','.....','#...#','#...#','.####','....#','####.'],
 122:['.....','.....','#####','...#.','..#..','.#...','#####'],
}
AGUDA=['....#','...#.']
VIRG=['.###.','.....']
DIER=['.#.#.','.....']
def _acc(rows, mark):
 return _bits(mark) + _bits(rows)

accented = {}
for cp, base in ((225,97),(233,101),(237,105),(243,111),(250,117)):
 accented[cp] = _acc(lowercase[base], AGUDA)
accented[252] = _acc(lowercase[117], DIER)
accented[241] = _acc(lowercase[110], VIRG)
UP = {193:[17,17,17,31,17,17,17],201:[31,16,16,30,16,16,31],205:[14,4,4,4,4,4,14],
      211:[14,17,17,17,17,17,14],218:[17,17,17,17,17,17,14],220:[17,17,17,17,17,17,14],
      209:[17,17,19,21,25,17,17]}
UPROWS = {
 193:['.....','.....','.###.','#...#','#####','#...#','#...#'],
 201:['.....','.....','#####','#....','####.','#....','#####'],
 205:['.....','.....','.###.','..#..','..#..','..#..','.###.'],
 211:['.....','.....','.###.','#...#','#...#','#...#','.###.'],
 218:['.....','.....','#...#','#...#','#...#','#...#','.###.'],
 220:['.....','.....','#...#','#...#','#...#','#...#','.###.'],
 209:['.....','.....','#...#','##..#','#.#.#','#..##','#...#'],
}
for cp in UP:
 accented[cp] = _acc(UPROWS[cp], AGUDA if cp not in (220,209) else (DIER if cp==220 else VIRG))

patterns={32:[0]*7,ord('-'):[0,0,0,31,0,0,0],ord('.'):[0,0,0,0,0,0,4],ord('/'):[1,2,2,4,8,8,16],ord('+'):[0,4,4,31,4,4,0],ord(':'):[0,4,4,0,4,4,0],176:[6,9,6,0,0,0,0]}
for i,g in enumerate(latin):patterns[65+i]=g
for cp,g in lowercase.items():patterns[cp]=_bits(g)
for cp,g in accented.items():patterns[cp]=g
for i,g in enumerate(ru):patterns[1040+i]=patterns[1072+i]=g
patterns[1025]=patterns[1105]=[10,0,31,16,30,16,31]
for i,g in enumerate([[14,17,19,21,25,17,14],[4,12,4,4,4,4,14],[14,17,1,2,4,8,31],[30,1,1,14,1,1,30],[2,6,10,18,31,2,2],[31,16,16,30,1,1,30],[14,16,16,30,17,17,14],[31,1,2,4,8,8,8],[14,17,17,14,17,17,14],[14,17,17,15,1,1,14]]):patterns[48+i]=g
bitmap=[];dsc=['{0}'];codepoints=sorted(patterns)
for cp in codepoints:
 rows=patterns[cp];bits=[]
 if cp in (1049,1081):rows=[10,4]+patterns[1048]
 elif cp in (1025,1105):rows=[10,0]+patterns[1045]
 height=len(rows)*3-1
 for y in range(height):
  for x in range(14):bits.append(int(x%3<2 and y%3<2 and bool(rows[y//3]&(16>>(x//3)))))
 offset=len(bitmap)
 for i in range(0,len(bits),8):bitmap.append(sum(v<<(7-k) for k,v in enumerate(bits[i:i+8])))
 dsc.append('{.bitmap_index=%d,.adv_w=%d,.box_w=14,.box_h=%d,.ofs_y=2}'%(offset,18*16 if cp!=32 else 9*16,height))
out='''/* Generated by tools/make-zero-dot-font.py. Original 5x7 dot-cell artwork. */
#include "dotfont.h"
#include "src/gui/fonts/fonts.h"
'''
out+='static const uint8_t pixels[]={'+','.join(map(str,bitmap))+'};\n'
out+='static const lv_font_fmt_txt_glyph_dsc_t glyphs[]={'+',\n'.join(dsc)+'};\n'
out+='static const uint16_t points[]={'+','.join(str(cp-32) for cp in codepoints)+'};\n'
out+='static const lv_font_fmt_txt_cmap_t cmap[]={ {.range_start=32,.range_length=1106-32,.glyph_id_start=1,.unicode_list=points,.list_length='+str(len(codepoints))+',.type=LV_FONT_FMT_TXT_CMAP_SPARSE_TINY} };\n'
out+='static const lv_font_fmt_txt_dsc_t descriptor={.glyph_bitmap=pixels,.glyph_dsc=glyphs,.cmaps=cmap,.cmap_num=1,.bpp=1};\n'
out+='const lv_font_t zero_font_dot={.get_glyph_dsc=lv_font_get_glyph_dsc_fmt_txt,.get_glyph_bitmap=lv_font_get_bitmap_fmt_txt,.line_height=32,.base_line=3,.dsc=&descriptor,.fallback=&font_ui_24};\n'
(root/'sonix-player/src/gui/zero/dotfont.c').write_text(out)
(root/'sonix-player/src/gui/zero/dotfont.h').write_text('#pragma once\n#include "lvgl/lvgl.h"\nextern const lv_font_t zero_font_dot;\n')
