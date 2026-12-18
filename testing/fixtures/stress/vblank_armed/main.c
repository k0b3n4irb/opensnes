/**
 * vblank_armed - work done while the main thread waits for the NMI
 *
 * Work that can be cut into short slices (a stream, a decompressor) run in
 * the time left before the VBlank. Each form below runs the same 224 frames:
 * the frame's own work ends at line 200 on every other one, and on the others
 * a little later each time, from about two scanlines before the NMI to a few
 * hundred cycles before it. Every frame should take exactly one frame; the ROM
 * counts those that took more (r_late[form]) and the slices run (r_slices).
 *
 *   0 plain   WaitForVBlank() alone: the reference, never late
 *   1 before  the slices, then WaitForVBlank(): the test of the line costs
 *             more than what is left, the NMI finds the main thread not
 *             ready (a lag frame)
 *   2 armed   vblankArm(), the slices, then WaitForVBlank(): it raises the
 *             flag again; when the NMI came since the last test it sleeps a
 *             whole frame
 *   3 wait    vblankArm(), the slices, then vblankWaitArmed() (system.h):
 *             never late
 *
 * The slice loop reads the scanline first, then the flag: the other order
 * lets an NMI that lands between the two start a slice after it.
 */
#include <snes.h>

#define ARRIVALS 224
#define FORMS    4
#define LIMIT    218                    /* no slice starts from this line on */

u16 r_late[FORMS];
u16 r_slices[FORMS];
u16 r_slices_differ;                    /* forms 1, 2, 3 ran a different number of slices */
u16 r_lags[FORMS];                      /* lag frames counted by the NMI during the form */
u16 r_done;
static volatile u8 sink;
extern volatile u16 lag_frame_counter;  /* crt0: +1 per NMI that found the main thread not ready */

static u8 scanline(void) {
    sink = REG_STAT78;                  /* OPVCT's read toggle back to the low byte */
    sink = REG_SLHV;                    /* latch H and V */
    return REG_OPVCT;
}

static void slice(void) {
    u8 i;
    for (i = 0; i < 16; i++) sink = i;
}

/* The frame's own work: to line `to`, then `d` short steps more. */
static void frameWork(u8 to, u16 d) {
    while (scanline() >= 224) {}
    while (scanline() < to) {}
    while (d) d--;
}

static void form(u8 f) {
    u16 d, start, taken, lag0;
    lag0 = lag_frame_counter;
    for (d = 0; d < ARRIVALS; d++) {
        WaitForVBlank();
        start = frame_count;
        frameWork((d & 1) ? 223 : 200, d >> 4);
        if (f >= 2) vblankArm();
        if (f) {
            while (scanline() < LIMIT && (f == 1 || !vblankPassed())) {
                slice();
                r_slices[f]++;
            }
        }
        if (f == 3) vblankWaitArmed();
        else WaitForVBlank();
        taken = frame_count - start;
        if (taken > 1) r_late[f]++;
    }
    r_lags[f] = lag_frame_counter - lag0;
}

int main(void) {
    u8 f;
    consoleInit();
    for (f = 0; f < FORMS; f++) form(f);
    r_slices_differ = (r_slices[1] != r_slices[2]) || (r_slices[1] != r_slices[3]);
    r_done = 0xC0DE;
    while (1) WaitForVBlank();
    return 0;
}
