/* An immediate is as wide as the accumulator (2026-12-08): a byte store
 * leaves A in 8-bit mode, and the next byte store's value, a symbol's
 * address, was `lda.w #tab` under that `sep #$20`. */
typedef unsigned char u8; typedef unsigned short u16;
extern u8 tab[];
#define R(a) (*(volatile u8 *)(a))
void two_stores(void) { R(0x4330) = 4; R(0x4332) = (u8)(u16)tab; }
void one_store(void) { R(0x4332) = (u8)(u16)tab; }
void off_byte(void) { R(0x4330) = 4; R(0x4332) = (u8)(u16)(tab + 3); }
void fn_byte(void) { R(0x4330) = 4; R(0x4332) = (u8)(u16)fn_byte; }
static u8 st[4];
void stat_byte(void) { R(0x4330) = 4; R(0x4332) = (u8)(u16)st; }
void plain_store(void) { st[1] = 4; st[2] = (u8)(u16)tab; }
void hi_byte(void) { R(0x4330) = 4; R(0x4333) = (u8)((u16)tab >> 8); }
void bank_byte(void) { R(0x4330) = 4; R(0x4334) = (u8)((unsigned long)tab >> 16); }
