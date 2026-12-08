/*
 * An immediate is as wide as the accumulator (2026-12-08, emitload in the
 * w65816 emitter). A byte store leaves A in 8-bit mode for the next one;
 * a second byte store whose value is a symbol's address (`(u8)(u16)tab`)
 * was emitted `lda.w #tab` under that `sep #$20`: the CPU took two bytes
 * for the `lda #`, then ran the symbol's high byte as an opcode. It is now
 * `lda.b #<(tab)`.
 *
 * Each function below stores a constant byte, then the low byte of an
 * address (extern-style object, object + offset, a static, a function, a
 * FAR object), straight to an object and through a pointer known at run
 * time. test_byte_imm.py reads the expected bytes from the .sym file and
 * asserts them, with `done`, on luna.
 */
#include <snes.h>

u8 tab[8];
static u8 st[4];
FAR u8 ftab[4];

volatile u8 out[16];
volatile u8 *volatile pa;
volatile u8 *volatile pb;
u16 step;
u16 done;

__attribute__((noinline)) void target_fn(void) { step++; }

__attribute__((noinline)) void s_sym(void) { out[0] = 4; out[1] = (u8)(u16)tab; }
__attribute__((noinline)) void s_off(void) { out[2] = 5; out[3] = (u8)(u16)(tab + 3); }
__attribute__((noinline)) void s_static(void) { out[4] = 6; out[5] = (u8)(u16)st; }
__attribute__((noinline)) void s_fn(void) { out[6] = 7; out[7] = (u8)(u16)target_fn; }
__attribute__((noinline)) void s_far(void) { out[8] = 8; out[9] = (u8)(u16)ftab; }
/* three in a row: the third is emitted with A still 8 bits */
__attribute__((noinline)) void s_three(void)
{
    out[10] = 9;
    out[11] = (u8)(u16)(tab + 1);
    out[12] = (u8)(u16)(st + 2);
}
/* through pointers: the value is loaded before the address goes to X */
__attribute__((noinline)) void s_ptr(void)
{
    *pa = 10;
    *pb = (u8)(u16)(tab + 5);
}

int main(void)
{
    pa = &out[13];
    pb = &out[14];
    s_sym();
    step = 1;
    s_off();
    step = 2;
    s_static();
    step = 3;
    s_fn();
    step = 4;
    s_far();
    step = 5;
    s_three();
    step = 6;
    s_ptr();
    step = 7;
    st[0] = tab[0];             /* keep the static and the FAR object */
    ftab[0] = st[0];
    done = 0xBEEF;
    while (1) {
    }
    return 0;
}
