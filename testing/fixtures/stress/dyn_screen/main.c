/*
 * The dynamic sprite engine on the screen under OBJ_SIZE16_L64 and
 * OBJ_SIZE32_L64 (stress fixture): what the PPU draws, not what the engine
 * left in OAM (dyn_sizes reads that).
 *
 * Two solid sprites a phase, drawn through oamMetaDrawDyn in force blank,
 * the queue drained, the screen on, redrawn every frame:
 *   small half (colour 1, red)    at x 32,  y 100
 *   large half (64x64, green)     at x 128, y 60
 * Phase 1: OBJ_SIZE16_L64, the small half is 16x16 (frames 1-60).
 * Phase 2: OBJ_SIZE32_L64, the small half is 32x32.
 * A small half drawn as a large one shows as a 64x64 red square or as tiles
 * of the wrong name table (black). The large 64x64 half is not streamed by
 * the engine (sprite.h: "64x64 dynamic streaming is not currently
 * supported", the call is skipped): no green anywhere is the contract, and
 * the manifest pins it. A change that streams it changes both hashes.
 *
 * Sheet: 128 px wide (16 names a tile row), tiles 0..7 of each row filled.
 */
#include <snes.h>

#define T(a, b) a,b,a,b,a,b,a,b,a,b,a,b,a,b,a,b, \
                0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
#define TILES(a, b) T(a,b),T(a,b),T(a,b),T(a,b),T(a,b),T(a,b),T(a,b),T(a,b)
#define PAD256 \
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, \
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, \
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, \
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, \
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, \
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, \
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, \
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
#define ROW(a, b) TILES(a, b), PAD256
#define SHEET(a, b) { ROW(a,b), ROW(a,b), ROW(a,b), ROW(a,b), \
                      ROW(a,b), ROW(a,b), ROW(a,b), ROW(a,b) }

static const u8 sheet_small[4096] = SHEET(0xFF, 0x00);   /* colour 1 */
static const u8 sheet_large[4096] = SHEET(0x00, 0xFF);   /* colour 2 */

static const MetaspriteItem one[] = {
    METASPR_ITEM(0, 0, 0, OBJ_PRIO(3)),
    METASPR_TERM
};

static const u16 pal[3] = { 0, RGB(31, 0, 0), RGB(0, 31, 0) };

u16 phase;      /* 1 then 2 */
u16 r_done;

/* Drawn every frame: the NMI hides the sprites a frame did not draw. */
static void draw(void)
{
    oamMetaDrawDyn(0, 32, 100, one, sheet_small, OBJ_SMALL);
    oamMetaDrawDyn(1, 128, 60, one, sheet_large, OBJ_LARGE);
}

static void scene(u8 mode)
{
    OamDynamicConfig cfg;
    cfg.vramLarge = 0x0000;
    cfg.vramSmall = 0x1000;
    cfg.slotLargeInit = 0;
    cfg.slotSmallInit = 0;
    cfg.sizeMode = mode;
    WaitForVBlank();
    setScreenOff();
    oamClear();
    oamDynamicInit(&cfg);
    oambuffer[0].oamrefresh = 1;
    oambuffer[1].oamrefresh = 1;
    draw();
    oamDynamicDrainQueue();
    setScreenOn();
}

int main(void)
{
    u8 i;
    consoleInit();
    setMode(BG_MODE1, 0);
    setMainScreen(LAYER_OBJ);
    setColor(0, RGB(0, 0, 0));
    for (i = 0; i < 3; i++)
        setColor(OBJ_CGRAM_BASE + i, pal[i]);
    phase = 1;
    scene(OBJ_SIZE16_L64);
    for (i = 0; i < 60; i++) {
        draw();
        WaitForVBlank();
    }
    phase = 2;
    scene(OBJ_SIZE32_L64);
    r_done = 0xC0DE;
    while (1) {
        draw();
        WaitForVBlank();
    }
    return 0;
}
