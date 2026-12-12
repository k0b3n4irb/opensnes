// peephole_pop_defer (2026-12-12): the release of a call waits for the next
// release of the same straight line, the stack operands between read with
// the bytes that wait.
typedef unsigned int u16;
u16 acc;
u16 f(u16 a, u16 b, u16 c);
void g(u16 a, u16 b);
void bump(u16 *p);

// Four calls: three releases wait, the last joins the frame's (24 bytes).
void run(u16 x) { acc += f(x, 1, 2); acc += f(x + 1, 3, 4); g(x, 5); g(x, 6); }

// The address of v is taken before: v does not move, its reads move by
// the bytes that wait (6, then 10).
void ad(u16 x) { u16 v = x; acc += f(x, 1, 2); bump(&v); acc += v; }

// Refused across the branch and its labels; the second call's release
// joins the frame's.
void br(u16 x) { acc += f(x, 1, 2); if (acc > 7) acc++; acc += f(x, 3, 4); }
