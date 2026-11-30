/**
 * @file main.c
 * @brief A label named from a namespaced include (test_link_namespace.py).
 *
 * `ns_ptr` (data.asm) holds the address of `nsp.ns_words`, which holds the
 * address of `ns_target` (a plain reference) and the low word of
 * `ns_target + 1` (a calculation), both written in ns_part.asm as
 * `nsp.ns_target`. Reading `ns_target` through that chain proves the link
 * resolved both forms to the global label and kept its section.
 */
#include <snes.h>

extern const u32 ns_ptr;

/** @brief the two bytes at ns_target, read through nsp.ns_words */
u8 r_bytes[2];
/** @brief the calculation's word minus the reference's low word: 1 */
u16 r_delta;
/** @brief $BEEF once the results are written */
u16 done;

int main(void) {
    const u8 *words;
    const u8 *target;
    u32 addr;

    consoleInit();
    words = (const u8 *)ns_ptr;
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
