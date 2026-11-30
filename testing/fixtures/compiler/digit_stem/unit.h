/* The body of every digit-named source of this fixture: one of each object
 * whose label carries the unit's prefix (a file-scope static, string
 * literals, a file-scope compound literal, a block-scope static, __func__).
 * The including file defines UNIT_FN and UNIT_K. Called f(0) then f(1), the
 * second call returns UNIT_K + 'd' + 5 + 'u' + 2 = UNIT_K + 0xE0. */
#include <snes.h>

static u16 k = UNIT_K;
static const char *const names[] = {"ab", "cd"};
static const u8 *const lit = (const u8[]){3, 5, 7};

u16 UNIT_FN(u16 i)
{
    static u16 calls;

    calls++;
    return k + (u8)names[i & 1][1] + lit[i] + (u8)__func__[0] + calls;
}
