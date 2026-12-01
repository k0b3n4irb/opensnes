/*
 * slotbench, scale scenes: many dynamic sprites of 8x8, 16x16 and 32x32
 * whose frames change every frame (scale.py writes scenario.h). What the
 * draw pass costs when the upload queue holds tens of waiting frames.
 * Contributor bench, not an example.
 *
 * SC_MODE    the engine's size pair (OBJ_SIZE*)
 * SC_N32     sprites drawn with oamDynamic32Draw (ids 0..)
 * SC_N16     sprites drawn with oamDynamic16Draw (after them)
 * SC_N8      sprites drawn with oamDynamic8Draw (after them)
 * SC_EVERY   1: every sprite gets a new frame every frame; 2: half of
 *            them each frame (even ids on even frames, odd on odd);
 *            0: none (the draw pass without uploads)
 */
#include <snes.h>
#include "scenario.h"

#define SC_N (SC_N32 + SC_N16 + SC_N8)

extern void oamDynamic32Draw(u16 id);
extern void oamDynamic16Draw(u16 id);
extern void oamDynamic8Draw(u16 id);

/* read back with `luna state --peek` */
u16 sc_ticks;        /* main-loop turns: one per frame unless the frame lags */
u16 sc_asked;        /* new frames asked */
u16 sc_taken;        /* of them, taken by a draw (refresh flag cleared) */
u16 sc_frame;

static void draw_pass(void)
{
    u16 i;
    for (i = 0; i < SC_N32; i++) oamDynamic32Draw(i);
    for (; i < SC_N32 + SC_N16; i++) oamDynamic16Draw(i);
    for (; i < SC_N; i++) oamDynamic8Draw(i);
}

int main(void)
{
    u16 i, asked, pending;
    static const OamDynamicConfig dyn = {
        .vramLarge = 0x0000, .vramSmall = 0x1000,
        .slotLargeInit = 0, .slotSmallInit = 0,
        .sizeMode = SC_MODE,
    };

    consoleInit();
    setScreenOff();
    oamDynamicInit(&dyn);
    for (i = 0; i < SC_N; i++) {
        oambuffer[i].oamx = (s16)((i * 9) & 0xFF);
        oambuffer[i].oamy = (s16)((i >> 4) * 24 + 8);
        oambuffer[i].oamattribute = OBJ_PRIO(3);
        OAM_SET_GFX(i, frame_src[i & 7]);
        oambuffer[i].oamframeid = 0;
        oambuffer[i].oamrefresh = 1;
    }
    draw_pass();
    oamDynamicDrainQueue();
    setScreenOn();

    for (;;) {
        WaitForVBlank();
        sc_ticks++;
        sc_frame++;
        asked = 0;
#if SC_EVERY
        for (i = 0; i < SC_N; i++) {
#if SC_EVERY == 2
            if ((i ^ sc_frame) & 1) continue;
#endif
            OAM_SET_GFX(i, frame_src[(i + sc_frame) & 7]);
            oambuffer[i].oamrefresh = 1;
            asked++;
        }
#endif
        pending = 0;
        for (i = 0; i < SC_N; i++) pending += oambuffer[i].oamrefresh;
        draw_pass();
        sc_asked += asked;
        for (i = 0; i < SC_N; i++) pending -= oambuffer[i].oamrefresh;
        sc_taken += pending;
    }
    return 0;
}
