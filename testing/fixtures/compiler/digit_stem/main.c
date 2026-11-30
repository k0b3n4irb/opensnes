/* Sources whose names start with a digit (1unit.c, 8bit.c, 12.c, 0x1.c,
 * 1b.c, 0FFh.c, 1e5.c, 9.c), each holding a string literal, a compound
 * literal, a block-scope static, __func__ and a file-scope static (unit.h).
 * Their labels carry the unit's prefix; until 2026-11-30 that prefix was the
 * bare stem (`1unit_string.1`), which WLA-DX reads as a number, and the
 * assembly failed (`Couldn't parse ".dl".`; for 0FFh.c `Invalid use of
 * modulo`). The driver now writes `tu_<stem>` for a stem that starts with a
 * digit. test_digit_stem.py reads the eight results back. */
#include <snes.h>

extern u16 unit_1unit(u16 i);
extern u16 unit_8bit(u16 i);
extern u16 unit_12(u16 i);
extern u16 unit_0x1(u16 i);
extern u16 unit_1b(u16 i);
extern u16 unit_0FFh(u16 i);
extern u16 unit_1e5(u16 i);
extern u16 unit_9(u16 i);

u16 r_1unit, r_8bit, r_12, r_0x1, r_1b, r_0FFh, r_1e5, r_9;
u16 done;

int main(void)
{
    consoleInit();
    unit_1unit(0); r_1unit = unit_1unit(1);
    unit_8bit(0);  r_8bit = unit_8bit(1);
    unit_12(0);    r_12 = unit_12(1);
    unit_0x1(0);   r_0x1 = unit_0x1(1);
    unit_1b(0);    r_1b = unit_1b(1);
    unit_0FFh(0);  r_0FFh = unit_0FFh(1);
    unit_1e5(0);   r_1e5 = unit_1e5(1);
    unit_9(0);     r_9 = unit_9(1);
    done = 0xBEEF;
    while (1)
        WaitForVBlank();
    return 0;
}
