/*
 * A 32-bit shift by 8 to 15 is a byte move and the rest per bit, right
 * (emit_kl_shift_byte in the w65816 emitter, 2026-12-12, shr and sar) and
 * left (emit_kl_shl_byte, the same day).
 *
 * main sweeps the 65 536 values of w; from each it builds a 32-bit x
 * whose two halves differ (and whose bit 31 is set half the time), shifts
 * it by 8, 9, 11, 15 (logical) and 8, 9, 12, 15 (arithmetic) in functions
 * of their own, and left by 8, 9, 12, 15 (u32) and 8, 13 (s32), and
 * compares both halves with a reference made of u16 operations only: n
 * single-bit steps over the (high, low) pair. Chained shifts (x >> 8) >> 8
 * and (x << 8) << 8, and shifts of a value read from a global, are checked
 * too.
 */
#include <snes.h>

u16 bad_shr, bad_sar, bad_chain, bad_glob, bad_shl, bad_shl_more, done;
u32 gx;

#define SHR(name, n) __attribute__((noinline)) u32 name(u32 x) { return x >> n; }
#define SAR(name, n) __attribute__((noinline)) s32 name(s32 x) { return x >> n; }
SHR(shr8, 8) SHR(shr9, 9) SHR(shr11, 11) SHR(shr15, 15)
SAR(sar8, 8) SAR(sar9, 9) SAR(sar12, 12) SAR(sar15, 15)
__attribute__((noinline)) u32 chain(u32 x) { x = x >> 8; x = x >> 8; return x; }
__attribute__((noinline)) u32 glob(void) { return gx >> 8; }
#define SHL(name, n) __attribute__((noinline)) u32 name(u32 x) { return x << n; }
#define SSHL(name, n) __attribute__((noinline)) s32 name(s32 x) { return x << n; }
SHL(shl8, 8) SHL(shl9, 9) SHL(shl12, 12) SHL(shl15, 15)
SSHL(sshl8, 8) SSHL(sshl13, 13)
__attribute__((noinline)) u32 chainl(u32 x) { x = x << 8; x = x << 8; return x; }
__attribute__((noinline)) u32 globl(void) { return gx << 8; }

static void ref_shr(u16 *h, u16 *l, u16 n)
{
    while (n--) {
        *l = (u16)((*l >> 1) | ((*h & 1u) << 15));
        *h = (u16)(*h >> 1);
    }
}
static void ref_sar(u16 *h, u16 *l, u16 n)
{
    while (n--) {
        *l = (u16)((*l >> 1) | ((*h & 1u) << 15));
        *h = (u16)((*h >> 1) | (*h & 0x8000u));
    }
}
static void ref_shl(u16 *h, u16 *l, u16 n)
{
    while (n--) {
        *h = (u16)((*h << 1) | (*l >> 15));
        *l = (u16)(*l << 1);
    }
}
static u16 cmp(u32 r, u16 h, u16 l) { return (u16)r != l || (u16)(r >> 16) != h; }

int main(void)
{
    u16 w = 0, H, L, h, l;
    u32 x;

    do {
        H = (u16)(w * 0x9E37u + (w & 1u ? 0x8000u : 0u));
        L = w;
        x = ((u32)H << 16) | L;
        h = H; l = L; ref_shr(&h, &l, 8);  bad_shr += cmp(shr8(x), h, l);
        h = H; l = L; ref_shr(&h, &l, 9);  bad_shr += cmp(shr9(x), h, l);
        h = H; l = L; ref_shr(&h, &l, 11); bad_shr += cmp(shr11(x), h, l);
        h = H; l = L; ref_shr(&h, &l, 15); bad_shr += cmp(shr15(x), h, l);
        h = H; l = L; ref_sar(&h, &l, 8);  bad_sar += cmp((u32)sar8((s32)x), h, l);
        h = H; l = L; ref_sar(&h, &l, 9);  bad_sar += cmp((u32)sar9((s32)x), h, l);
        h = H; l = L; ref_sar(&h, &l, 12); bad_sar += cmp((u32)sar12((s32)x), h, l);
        h = H; l = L; ref_sar(&h, &l, 15); bad_sar += cmp((u32)sar15((s32)x), h, l);
        h = H; l = L; ref_shr(&h, &l, 16); bad_chain += cmp(chain(x), h, l);
        gx = x;
        h = H; l = L; ref_shr(&h, &l, 8);  bad_glob += cmp(glob(), h, l);
        h = H; l = L; ref_shl(&h, &l, 8);  bad_shl += cmp(shl8(x), h, l);
        h = H; l = L; ref_shl(&h, &l, 9);  bad_shl += cmp(shl9(x), h, l);
        h = H; l = L; ref_shl(&h, &l, 12); bad_shl += cmp(shl12(x), h, l);
        h = H; l = L; ref_shl(&h, &l, 15); bad_shl += cmp(shl15(x), h, l);
        h = H; l = L; ref_shl(&h, &l, 8);  bad_shl_more += cmp((u32)sshl8((s32)x), h, l);
        h = H; l = L; ref_shl(&h, &l, 13); bad_shl_more += cmp((u32)sshl13((s32)x), h, l);
        h = H; l = L; ref_shl(&h, &l, 16); bad_shl_more += cmp(chainl(x), h, l);
        h = H; l = L; ref_shl(&h, &l, 8);  bad_shl_more += cmp(globl(), h, l);
    } while (++w);
    done = 0xBEEF;
    while (1) {
    }
    return 0;
}
