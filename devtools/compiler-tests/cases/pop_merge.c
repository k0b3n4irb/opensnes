// peephole_pop_merge (2026-12-12): two stack releases with nothing between
// them are one add.
typedef unsigned int u16;
u16 acc;
u16 f(u16 a, u16 b, u16 c);
void g(u16 a, u16 b);

// V + V: the last void call's 4 bytes, then the 4 of the frame.
void vv(u16 x) { acc += f(x, 1, 2); acc += f(x + 1, 3, 4); g(x, 5); g(x, 6); }

// R + R: the last call's 6 bytes and the frame's 8, A kept through X.
u16 rr(u16 x) { u16 t = f(x, 1, 2); u16 u = f(t, x, 3); u16 v = f(u, t, 4); g(v, u); acc = t + u + v; return f(x, t, 7); }

// R + plx + plx: the frame of 4 bytes is two plx; X is dead at the rtl.
u16 rp(u16 x) { u16 t = f(x, 1, 2); g(t, x); return f(t, x, 1); }

// Refused: the join label between the call's release and the frame's.
void jn(u16 x) { u16 t = f(x, 1, 2); u16 u = f(t, x, 3); u16 v = f(u, t, 4); acc = t + u + v; if (x) g(x, t); }
