/* Two bytes packed into a word (mark_pack, emitter): `(u8)a | (b << 8)`
 * is b loaded, `xba`, a's low byte loaded on 8 bits. A mask other than
 * 255 is another value: left to the shifts and masks. */
typedef unsigned char u8;
typedef unsigned short u16;

u16 ga, gb, out1, out2, out3;

void p1(void) { out1 = (u8)ga | (gb << 8); }
void p2(void) { out2 = (gb << 8) | (ga & 0xFF); }
void p3(void) { out3 = (ga & 0x7F) | (gb << 8); }
