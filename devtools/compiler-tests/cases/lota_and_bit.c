/* Lot A: what A and the flags hold, kept where the rules forgot it.
 * (i) a mask test as a branch is `bit #k`, A keeps the value;
 * (ii) xflow keeps A across `sep` / `rep` of the widths;
 * (iii) N and Z followed through `jmp`, a `+` label, `bit`, a branch that
 *       reads no N; (iv) xflow reads an instruction on a `+` line. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
#define FAR __far

u16 g[8], h, r;

/* (i): both reloads of v go (the fall into the if, the join), and with
 * (iii) the join's load before `bit #128` too */
void word_flags(u16 k) {
    u16 v = g[k];
    if (v & 1) { v &= ~1; g[k] = v; }
    if (v & 128) h = 1;
    r = v + 3;
}

/* not taken: a 32-bit test (two halves) */
u32 l32;
void long_test(void) {
    if (l32 & 0x10000UL) h = 2;
}

/* not taken: the and's result is used again (x is too) */
void reused(u16 k) {
    u16 x = g[k];
    u16 m = x & 6;
    if (m) r = m + x;
}

/* not taken: a value read only by the test (A keeping it pays nothing) */
void once(u16 k) {
    if (g[k] & 2) h = 5;
}

/* taken: a volatile read once, tested, then used */
volatile u16 vreg;
void vol_test(void) {
    u16 v = vreg;
    if (v & 4) h = v;
}

/* (ii): the byte stored back under sep / rep, then tested again */
FAR u8 bflags[8];
void byte_flags(u16 k) {
    u16 f = bflags[k];
    if (f & 1) { f &= ~1; bflags[k] = f; }
    if (f & 128) h = 4;
    r = f + 3;
}

/* (iii): the key kept in A across `ldx` and the loop's `jmp` */
FAR u16 key[16];
void isort(u16 n) {
    u16 i, j, t;
    for (i = 1; i < n; i++) {
        t = key[i];
        for (j = i; j && key[j - 1] > t; j--)
            key[j] = key[j - 1];
        key[j] = t;
    }
}

/* (iv): a 0 / 1 made by a compare (`+<tab>lda.w #1`) in the same function */
u32 with_bool(u16 a) {
    u16 v = g[a & 7];
    u16 c = v > 0x1000;
    if (v & 1) { v &= ~1; g[a & 7] = v; }
    return ((u32)c << 16) | v;
}
