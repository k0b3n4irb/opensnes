/*
 * apu_order7f: the apu_order fixture (../apu_order/main.c, the same program)
 * built with the apustream module's buffers in WRAM bank $7F, and USER7F: a
 * project buffer of 4 KB in bank $7F too (user7f.asm), filled before the
 * stream and checked after it.
 */
#include "../apu_order/main.c"
