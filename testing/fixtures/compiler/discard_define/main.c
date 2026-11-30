/**
 * @file main.c
 * @brief Definitions written inside a discarded section (test_discard_define.py).
 *
 * `def_ptr` (data.asm) holds the address of `def_words`, which holds
 * `DEF_ALIAS` (a `.DEFINE` of `def_target`), `DEF_BANK` (of `:def_target`)
 * and the low word of `DEF_PLUS1` (of `def_target + 1`). The three
 * definitions are written in defs.asm inside a section nothing names, which
 * `wlalink -d` drops. Reading `def_target` through that chain proves the
 * link kept the section the definitions name and wrote their values.
 */
#include <snes.h>

extern const u32 def_ptr;

/** @brief the two bytes at def_target, read through DEF_ALIAS */
u8 r_bytes[2];
/** @brief DEF_PLUS1 minus DEF_ALIAS: 1 */
u16 r_delta;
/** @brief $BEEF once the results are written */
u16 done;

int main(void) {
    const u8 *words;
    const u8 *target;
    u32 addr;

    consoleInit();
    words = (const u8 *)def_ptr;
    addr = (u32)words[0] | ((u32)words[1] << 8) | ((u32)words[2] << 16);
    target = (const u8 *)addr;
    r_bytes[0] = target[0];
    r_bytes[1] = target[1];
    r_delta = (u16)((words[4] | (words[5] << 8)) - (words[0] | (words[1] << 8)));
    done = 0xBEEF;
    while (1)
        WaitForVBlank();
    return 0;
}
