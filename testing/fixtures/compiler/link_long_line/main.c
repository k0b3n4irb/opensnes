/**
 * @file main.c
 * @brief A ROM whose objects test_link_long_line.py links again from a deep directory.
 *
 * The program only has to be a real link: this object and the library's,
 * listed by absolute path in the link file `make` writes. `done` is $BEEF
 * once main has run, so the ROM linked from the long paths is run on luna too.
 */
#include <snes.h>

/** @brief $BEEF once main has run */
u16 done;

int main(void) {
    consoleInit();
    done = 0xBEEF;
    while (1)
        WaitForVBlank();
    return 0;
}
