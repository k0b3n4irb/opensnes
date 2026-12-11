/*
 * Two bytes packed into a word in five instructions (2026-12-11, mark_pack
 * in the w65816 emitter): `(u8)a | (b << 8)` reaches the emitter as an
 * extub (or `and 255`) of a, a shl by 8 of b and an `or`, and is emitted
 * as `lda b / xba / sep #$20 / lda a / rep #$20`, without any range fact.
 *
 * Every function below runs on the 65 536 values of w twice (main's
 * sweep): once with a = w and b a mix of w, once with b = w and a a mix:
 *   pk_cast()  (u8)a | (b << 8)                     taken
 *   pk_mask()  (a & 0xFF) | (b << 8)                taken
 *   pk_rev()   (b << 8) | (u8)a                     the other order, taken
 *   pk_same()  (u8)a | (a << 8)                     one operand, taken
 *   pk_s16()   (u8)a | (b << 8), a and b signed     taken
 *   pk_glob()  globals in, a global out             taken
 *   pk_m7f()   (a & 0x7F) | (b << 8)                NOT a pack; left alone
 *              (QBE_PACK_FAULT=1 takes it: the provoked fault)
 *   pk_loop()  the counter of a loop as either byte (an index register
 *              read on 8 bits)
 * Every result is compared with what C says it is, built without the
 * shape (`a % 256 + (b % 256) * 256`); the loop's own pack is also tested
 * for zero and for its sign (the 8-bit load sets N and Z from the low byte
 * only: a branch must not trust them). Each result also feeds a checksum
 * per form, which test_pack.py computes again on the host. A mismatch
 * sets its flag (`|=`): a count would wrap to 0 at 65 536 of them, which is
 * exactly what a mask of 127 taken for 255 gives over the two sweeps.
 */
#include <snes.h>

u16 ga, gb, gout;
u16 lbuf[64], hbuf[64];

u16 bad_cast, bad_mask, bad_rev, bad_same, bad_s16, bad_glob, bad_m7f, bad_nz, bad_neg, bad_loop;
u16 h_cast, h_mask, h_rev, h_same, h_s16, h_glob, h_m7f, h_loop;
u16 done;

__attribute__((noinline)) u16 pk_cast(u16 a, u16 b) { return (u8)a | (b << 8); }
__attribute__((noinline)) u16 pk_mask(u16 a, u16 b) { return (a & 0xFF) | (b << 8); }
__attribute__((noinline)) u16 pk_rev(u16 a, u16 b) { return (b << 8) | (u8)a; }
__attribute__((noinline)) u16 pk_same(u16 a) { return (u8)a | (a << 8); }
__attribute__((noinline)) s16 pk_s16(s16 a, s16 b) { return (s16)((u8)a | (b << 8)); }
__attribute__((noinline)) void pk_glob(void) { gout = (u8)ga | (gb << 8); }
__attribute__((noinline)) u16 pk_m7f(u16 a, u16 b) { return (a & 0x7F) | (b << 8); }
__attribute__((noinline)) void pk_loop(u16 k)
{
    u16 i;
    for (i = 0; i < 64; i++) {
        lbuf[i] = (u8)i | (k << 8);
        hbuf[i] = (u8)k | (i << 8);
    }
}

/* rotate by 5, xor, add (the bswap fixture's checksum) */
static u16 mix(u16 h, u16 r) { return (u16)((((h << 5) | (h >> 11)) ^ r) + 0x9E37u); }

static void one(u16 a, u16 b)
{
    u16 ref, r;

    ref = (u16)(a % 256u + (b % 256u) * 256u);
    r = pk_cast(a, b);
    bad_cast |= r != ref;
    h_cast = mix(h_cast, r);
    r = pk_mask(a, b);
    bad_mask |= r != ref;
    h_mask = mix(h_mask, r);
    r = pk_rev(a, b);
    bad_rev |= r != ref;
    h_rev = mix(h_rev, r);
    r = pk_same(a);
    bad_same |= r != (u16)(a % 256u + (a % 256u) * 256u);
    h_same = mix(h_same, r);
    r = (u16)pk_s16((s16)a, (s16)b);
    bad_s16 |= r != ref;
    h_s16 = mix(h_s16, r);
    ga = a;
    gb = b;
    pk_glob();
    bad_glob |= gout != ref;
    h_glob = mix(h_glob, gout);
    r = pk_m7f(a, b);
    bad_m7f |= r != (u16)(a % 128u + (b % 256u) * 256u);
    h_m7f = mix(h_m7f, r);
    /* this function's own pack, then a branch on its value */
    r = (u8)a | (b << 8);
    if (r)
        bad_nz |= ref == 0;
    else
        bad_nz |= ref != 0;
    if ((s16)r < 0)
        bad_neg |= ref < 0x8000u;
    else
        bad_neg |= ref >= 0x8000u;
}

int main(void)
{
    u16 w = 0, i;

    do {
        one(w, (u16)(w * 40503u + 0x1234u));
        one((u16)(w * 25033u ^ 0x5A5Au), w);
    } while (++w);
    for (w = 0; w < 512; w += 37) {
        pk_loop(w);
        for (i = 0; i < 64; i++) {
            bad_loop |= lbuf[i] != (u16)(i + (w % 256u) * 256u);
            bad_loop |= hbuf[i] != (u16)(w % 256u + i * 256u);
            h_loop = mix(h_loop, lbuf[i]);
            h_loop = mix(h_loop, hbuf[i]);
        }
    }
    done = 0xBEEF;
    while (1) {
    }
    return 0;
}
