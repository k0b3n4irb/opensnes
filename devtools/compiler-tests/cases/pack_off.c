/* pack with the rule off: the masks and the `ora`. */
typedef unsigned char u8;
typedef unsigned short u16;

u16 ga, gb, out1;

void p1(void) { out1 = (u8)ga | (gb << 8); }
