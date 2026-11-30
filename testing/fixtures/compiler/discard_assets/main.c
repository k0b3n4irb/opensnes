/**
 * @file main.c
 * @brief What the link keeps of the asset banks (test_discard_assets.py).
 *
 * `used_blob` (data.asm) and `used_table` are read here by name: they stay.
 * `unused_blob` and `unused_table` are named by nothing: `wlalink -d` drops
 * them, and the link names `unused_blob` in its output. `kept_blob` is named
 * by nothing either but is declared ASSET_SECTION_KEEP: it stays.
 * `sized_blob` is named only through `_sizeof_sized_blob`, `bank_blob` only
 * through its bank byte `:bank_blob`, both in `blob_sizes`: they stay.
 */
#include <snes.h>

extern const u8 used_blob[];
extern const u8 blob_sizes[];

const u8 used_table[4] = {0x10, 0x20, 0x30, 0x40};
const u8 unused_table[256] = {1, 2, 3, 4};

/** @brief used_blob[0..3] + used_table[0..3], byte by byte */
u8 r_sum[4];
/** @brief blob_sizes (data.asm): _sizeof_sized_blob, :bank_blob, 0 */
u8 r_sizes[4];
/** @brief $BEEF once r_sum is written */
u16 done;

int main(void) {
    u8 i;
    consoleInit();
    for (i = 0; i < 4; i++)
        r_sum[i] = (u8)(used_blob[i] + used_table[i]);
    for (i = 0; i < 4; i++)
        r_sizes[i] = blob_sizes[i];
    done = 0xBEEF;
    while (1)
        WaitForVBlank();
    return 0;
}
