/*
 * scene.c — the same library calls through both SDKs.
 *
 * Each row is what a game asks of the library in one frame, repeated REPS
 * times: read the pad, scroll three backgrounds, place 32 sprites, move
 * them, change their size, send 2 KB to VRAM, print 20 characters. ROW
 * (from which.h) selects the row; CALLS = 0 compiles the same loops with
 * the library calls left out — the loop bodies are empty — and the runner
 * subtracts that ROM from the one with CALLS = 1: what remains is the
 * calls, arguments included, and nothing of the loop around them.
 *
 * PVS (from which.h) is 1 when PVSnesLib builds this file. The names and
 * the argument lists differ between the SDKs; the work asked for does not.
 */
#include <snes.h>
#include "which.h"
#if !PVS
#include <snes/vramqueue.h>
#include <snes/map.h>
#endif

u16 res;
u16 done;

#define REPS 20

/* Every loop of a row calls this, with the calls and without: a loop with
 * no call in its body would keep its counter in X (the compiler's loop rule,
 * 2026-10-12) while the loop around the library calls cannot, and the
 * subtraction of the empty ROM would then count the difference as the
 * calls' cost. With the same call in both, the loops cost the same. */
void bench_nop(void) { }

static u8 payload[2048];

void row_pad(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
        for (i = 0; i < 10; i++) {
            bench_nop();
#if CALLS
#if PVS
            res += padsCurrent(0);
            res += padsDown(0);
            res += padsUp(0);
#else
            res += padHeld(0);
            res += padPressed(0);
            res += padReleased(0);
#endif
#endif
        }
    }
}

void row_scroll(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
        for (i = 0; i < 10; i++) {
            bench_nop();
#if CALLS
            bgSetScroll(0, r + i, i);
            bgSetScroll(1, r, r);
            bgSetScroll(2, i, r + i);
#endif
        }
    }
}

void row_oamset(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
        for (i = 0; i < 32; i++) {
            bench_nop();
#if CALLS
#if PVS
            oamSet(i << 2, i << 3, r + i, 3, 0, 0, i, 0);
#else
            oamSet(i, i << 3, r + i, i, 0, 3, 0);
#endif
#endif
        }
    }
}

void row_oamxy(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
        for (i = 0; i < 32; i++) {
            bench_nop();
#if CALLS
#if PVS
            oamSetXY(i << 2, i << 3, r + i);
#else
            oamSetXY(i, i << 3, r + i);
#endif
#endif
        }
    }
}

/* The same 32 sprites through the three other ways to write a whole entry:
 *   oamfast:  the oamSetFast() macro, the arguments of oamset;
 *   oamattr:  oamSetAttr(), the attribute byte composed once by the game;
 *   oambatch: one oamSetBatch() call over arrays of x, y, tile and attr.
 * PVSnesLib has none of them and runs its oamSet(), as in oamset. */
static s16 bat_x[32];
static s16 bat_y[32];
static u8 bat_tile[32];
static u8 bat_attr[32];

void row_oamfast(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
        for (i = 0; i < 32; i++) {
            bench_nop();
#if CALLS
#if PVS
            oamSet(i << 2, i << 3, r + i, 3, 0, 0, i, 0);
#else
            oamSetFast(i, i << 3, r + i, i, 0, 3, 0);
#endif
#endif
        }
    }
}

void row_oamattr(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
        for (i = 0; i < 32; i++) {
            bench_nop();
#if CALLS
#if PVS
            oamSet(i << 2, i << 3, r + i, 3, 0, 0, i, 0);
#else
            oamSetAttr(i, i << 3, r + i, i, 0x30);
#endif
#endif
        }
    }
}

void row_oambatch(void) {
    u16 r, i;
#if !PVS
    static OamBatch bat;
    bat.x = bat_x; bat.y = bat_y; bat.tile = bat_tile; bat.attr = bat_attr;
    bat.first_id = 0; bat.count = 32;
#endif
    for (i = 0; i < 32; i++) {
        bat_x[i] = i << 3; bat_tile[i] = i; bat_attr[i] = 0x30;
    }
    for (r = 0; r < REPS; r++) {
        bench_nop();
        /* the game moves its sprites, in both ROMs */
        for (i = 0; i < 32; i++) bat_y[i] = r + i;
#if CALLS
#if PVS
        for (i = 0; i < 32; i++) oamSet(i << 2, bat_x[i], bat_y[i], 3, 0, 0, bat_tile[i], 0);
#else
        oamSetBatch(&bat);
#endif
#endif
    }
}

/* Sprites parked off screen: one call each, then the range in one call.
 * PVSnesLib has no per-sprite park that is not a visibility flag and no
 * range call but oamClear(first, count), which does the same job. */
void row_hideeach(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
        for (i = 0; i < 32; i++) {
            bench_nop();
#if CALLS
#if PVS
            oamSetVisible(i << 2, OBJ_HIDE);
#else
            oamHide(i);
#endif
#endif
        }
    }
}

void row_hiderange(void) {
    u16 r;
    for (r = 0; r < REPS; r++) {
        bench_nop();
#if CALLS
#if PVS
        oamClear(0, 32);
#else
        oamHideRange(0, 32);
#endif
#endif
    }
}

void row_oamsize(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
        for (i = 0; i < 32; i++) {
            bench_nop();
#if CALLS
#if PVS
            oamSetEx(i << 2, OBJ_LARGE, OBJ_SHOW);
#else
            oamSetSize(i, 1);
#endif
#endif
        }
    }
}

void row_dma(void) {
    u16 r;
    for (r = 0; r < REPS; r++) {
        bench_nop();
#if CALLS
        dmaCopyVram(payload, 0x4000, 2048);
#endif
    }
}

void row_text(void) {
    u16 r;
    for (r = 0; r < REPS; r++) {
        bench_nop();
#if CALLS
#if PVS
        consoleDrawText(2, 4 + (r & 15), "TWENTY CHARACTERS OK");
#else
        textPrintAt(2, 4 + (r & 15), "TWENTY CHARACTERS OK");
#endif
#endif
        /* the frame boundary: PVSnesLib uploads the text in its handler */
        WaitForVBlank();
    }
}

/* World-space sprites (issue #165): 19
 * sprites in world coordinates, 18 of 32x32 and one of 16x16, 13 of them on
 * screen, placed once a frame against a camera that moves.
 *   worldc: the loop in C, the same source for both SDKs, writing the OAM
 *           shadow directly — the cheapest a game could write it in C.
 *   world:  OpenSNES calls oamPlaceWorld(), twice (one size a call);
 *           PVSnesLib has no such call and runs the C loop. */
#define WN 19
static s16 wx[WN];
static s16 wy[WN];
static u8 wtile[WN];
static u8 wattr[WN];
static u8 wsize[WN];
static u8 wxhi[WN];
static u8 wseen[WN];

static void world_setup(void) {
    u16 i;
    for (i = 0; i < WN; i++) {
        wx[i] = (i < 12) ? i * 18 : 600 + i;       /* players 12-17 are off screen */
        wy[i] = 40 + (i & 3) * 40;
        wtile[i] = i << 2;
        wattr[i] = 0x20;
        wsize[i] = 32;
        wxhi[i] = 1 << ((i & 3) << 1);
        wseen[i] = 0;
    }
    wx[18] = 120;                                  /* the ball: 16x16, on screen */
    wsize[18] = 16;
}

static void world_c(u16 cam_x, u16 cam_y) {
    u16 id;
    for (id = 0; id < WN; id++) {
        u16 x = wx[id] - cam_x;
        u16 y = wy[id] - cam_y;
        u16 size = wsize[id];
        u8 *oam = (u8 *)oamMemory + (id << 2);
        u8 *high = (u8 *)oamMemory + 512 + (id >> 2);
        if ((u16)(x + size) < 256 + size && (u16)(y + size) < 224 + size) {
            oam[0] = x;
            oam[1] = y;
            oam[2] = wtile[id];
            oam[3] = wattr[id];
            if (x & 0x100) *high |= wxhi[id];
            else *high &= ~wxhi[id];
            wseen[id] = 1;
        } else {
            oam[0] = 1;
            oam[1] = 240;
            *high |= wxhi[id];
            wseen[id] = 0;
        }
    }
}

void row_worldc(void) {
    u16 r;
    world_setup();
    for (r = 0; r < REPS; r++) {
        bench_nop();
#if CALLS
        world_c(r, 0);
#endif
    }
}

void row_world(void) {
    u16 r;
#if !PVS
    static OamWorldBatch big;
    static OamWorldBatch small;
    big.x = wx; big.y = wy; big.tile = wtile; big.attr = wattr; big.visible = wseen;
    big.first_id = 0; big.count = 18; big.size = 32;
    small.x = wx + 18; small.y = wy + 18; small.tile = wtile + 18; small.attr = wattr + 18;
    small.visible = wseen + 18; small.first_id = 18; small.count = 1; small.size = 16;
#endif
    world_setup();
    for (r = 0; r < REPS; r++) {
        bench_nop();
#if CALLS
#if PVS
        world_c(r, 0);
#else
        oamPlaceWorld(&big, r, 0);
        oamPlaceWorld(&small, r, 0);
#endif
#endif
    }
}

/* The same 19 sprites sorted by depth: OAM slot i shows sprite word[i], the
 * arrays stay indexed by the sprite (a game that sorts its actors every
 * frame). OpenSNES gives oamPlaceWorld() the order array; PVSnesLib runs
 * the C loop with the same indirection. */
static u8 word[WN];

static void world_co(u16 cam_x, u16 cam_y) {
    u16 slot;
    for (slot = 0; slot < WN; slot++) {
        u16 id = word[slot];
        u16 x = wx[id] - cam_x;
        u16 y = wy[id] - cam_y;
        u16 size = wsize[id];
        u8 *oam = (u8 *)oamMemory + (slot << 2);
        u8 *high = (u8 *)oamMemory + 512 + (slot >> 2);
        if ((u16)(x + size) < 256 + size && (u16)(y + size) < 224 + size) {
            oam[0] = x;
            oam[1] = y;
            oam[2] = wtile[id];
            oam[3] = wattr[id];
            if (x & 0x100) *high |= wxhi[slot];
            else *high &= ~wxhi[slot];
            wseen[id] = 1;
        } else {
            oam[0] = 1;
            oam[1] = 240;
            *high |= wxhi[slot];
            wseen[id] = 0;
        }
    }
}

void row_worldo(void) {
    u16 r, i;
#if !PVS
    static OamWorldBatch big;
    static OamWorldBatch small;
    big.x = wx; big.y = wy; big.tile = wtile; big.attr = wattr; big.visible = wseen;
    big.first_id = 0; big.count = 18; big.size = 32; big.order = word;
    small.x = wx + 18; small.y = wy + 18; small.tile = wtile + 18; small.attr = wattr + 18;
    small.visible = wseen + 18; small.first_id = 18; small.count = 1; small.size = 16;
#endif
    world_setup();
    for (i = 0; i < 18; i++) word[i] = (i * 7) % 18;   /* a permutation of 0..17 */
    word[18] = 18;
    for (r = 0; r < REPS; r++) {
        bench_nop();
#if CALLS
#if PVS
        world_co(r, 0);
#else
        oamPlaceWorld(&big, r, 0);
        oamPlaceWorld(&small, r, 0);
#endif
#endif
    }
}

/* Six small VRAM transfers, 128 bytes each, as a game streaming sprite
 * frames makes in one VBlank (issue #165).
 *   vramc: six dmaCopyVram() calls, both SDKs.
 *   vramq: what the six cost IN VBLANK, where time is short. OpenSNES notes
 *          them during the frame (not timed: both ROMs do it) and pays one
 *          vramQueueFlush(); PVSnesLib has no queue and pays the six calls.
 *          In total the queue costs more than the calls (noting an entry is
 *          a call too); it is the VBlank it relieves. */
void row_vramc(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
        for (i = 0; i < 6; i++) {
            bench_nop();
#if CALLS
            dmaCopyVram(payload + (i << 7), 0x4000 + (i << 8), 128);
#endif
        }
    }
}

void row_vramq(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
        for (i = 0; i < 6; i++) {
            bench_nop();
#if PVS
#if CALLS
            dmaCopyVram(payload + (i << 7), 0x4000 + (i << 8), 128);
#endif
#else
            /* noted during the frame, in both ROMs: not what this row times */
            vramQueuePush(payload + (i << 7), 0x4000 + (i << 8), 128, VRAM_QUEUE_ROW);
#endif
        }
#if !PVS
#if CALLS
        vramQueueFlush();
#else
        vram_queue_count = 0;
#endif
#endif
    }
}

/* The map engine streaming a new column, then a new row (the row builder had
 * never been timed). A map of 128 x 64 entries; the camera moves one tile (8
 * pixels) a repetition, right for mapcol, down for maprow, so that every
 * mapUpdate() builds exactly one column of 29 entries or one row of 33.
 * mapUpdateCamera() runs in both ROMs and cancels; mapUpdate() is the row. The
 * entries are varied (tile ids, both flip bits) though no SDK's cost depends
 * on them. Both SDKs have the four calls under these names. */
#define BMW 128
#define BMH 64
static const u16 bench_map[3 + BMW * BMH] = {
    BMW * 8, BMH * 8, BMW * BMH * 2,
    0x0001, 0x4002, 0x8003, 0xC004, 0x0105, 0x0206, 0x03FF, 0x0000
};
static const u16 bench_tiles[2048] = { 0x0000, 0x0001, 0x2002, 0x0403, 0x0004, 0x1C05 };
static const u16 bench_props[1024] = { 0x0000, 0xFF00 };

static void map_setup(void) {
    setScreenOff();
#if PVS
    mapLoad((u8 *)bench_map, (u8 *)bench_tiles, (u8 *)bench_props);
#else
    mapLoad((const u8 *)bench_map, (const u8 *)bench_tiles, (const u8 *)bench_props);
#endif
    mapUpdateCamera(0, 0);
    mapUpdate();
    setScreenOn();
}

void row_mapcol(void) {
    u16 r;
    map_setup();
    for (r = 0; r < REPS; r++) {
        bench_nop();
        /* the camera follows x - 128 once x is 128 ahead of it: 8 (r + 1) */
        mapUpdateCamera(128 + ((r + 1) << 3), 0);
#if CALLS
        mapUpdate();
#endif
    }
}

void row_maprow(void) {
    u16 r;
    map_setup();
    for (r = 0; r < REPS; r++) {
        bench_nop();
        /* the camera follows y - 144 once y is 144 below it: 8 (r + 1) */
        mapUpdateCamera(0, 144 + ((r + 1) << 3));
#if CALLS
        mapUpdate();
#endif
    }
}

/* oamHideRange at the two ends of its range: one sprite, all 128. PVSnesLib
 * runs oamClear(first, count), as in hiderange. */
void row_hide1(void) {
    u16 r;
    for (r = 0; r < REPS; r++) {
        bench_nop();
#if CALLS
#if PVS
        oamClear(40, 1);
#else
        oamHideRange(10, 1);
#endif
#endif
    }
}

void row_hide128(void) {
    u16 r;
    for (r = 0; r < REPS; r++) {
        bench_nop();
#if CALLS
#if PVS
        oamClear(0, 128);
#else
        oamHideRange(0, 128);
#endif
#endif
    }
}

/* Eight 16-byte copies from ROM to the WRAM data port ($2180), eight
 * dmaTransfer() calls: the generic call, where a game sends many small
 * pieces (a decompressor's output, sprite frames staged in RAM). The WRAM
 * address is set before the copies, in both ROMs. PVSnesLib has no generic
 * DMA call: the row is OpenSNES's alone (run.py, OSN_ONLY). */
#if !PVS
static const u8 small_src[128] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };

void row_dmasmall(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
        *(vu16 *)0x2181 = 0x8000;      /* WMADD = $7F:8000 */
        *(vu8 *)0x2183 = 0x01;
        for (i = 0; i < 8; i++) {
            bench_nop();
#if CALLS
            dmaTransfer(1, 0x00, small_src + (i << 4), 0x80, 16);
#endif
        }
    }
}
#endif

/* All of it in one frame, REPS frames in a row: the pad, three scrolls, 32
 * sprites placed, 20 characters, then the frame boundary — where each SDK's
 * handler sends what the calls left for it (PVSnesLib uploads the sprite
 * table every frame, OpenSNES when a sprite changed). */
void row_frame(void) {
    u16 r, i;
    for (r = 0; r < REPS; r++) {
        bench_nop();
#if CALLS
#if PVS
        res += padsCurrent(0);
        res += padsDown(0);
        consoleDrawText(2, 4 + (r & 15), "TWENTY CHARACTERS OK");
#else
        res += padHeld(0);
        res += padPressed(0);
        textPrintAt(2, 4 + (r & 15), "TWENTY CHARACTERS OK");
#endif
        bgSetScroll(0, r, r);
        bgSetScroll(1, r, 0);
        bgSetScroll(2, 0, r);
#endif
        for (i = 0; i < 32; i++) {
            bench_nop();
#if CALLS
#if PVS
            oamSet(i << 2, i << 3, r + i, 3, 0, 0, i, 0);
#else
            oamSet(i, i << 3, r + i, i, 0, 3, 0);
#endif
#endif
        }
        WaitForVBlank();
    }
}

int main(void) {
#if PVS
    /* PVSnesLib 4.6 carries its font in the library (map $6800, gfx $3000,
     * offset 0); 4.5 needed the example's own tilfont/palfont. */
    consoleInitDefaultText(0);
    bgSetGfxPtr(0, 0x2000);
    bgSetMapPtr(0, 0x6800, SC_32x32);
    setMode(BG_MODE1, 0);
#else
    textModeInit();
#endif
#if ROW == 1
    row_pad();
#elif ROW == 2
    row_scroll();
#elif ROW == 3
    row_oamset();
#elif ROW == 4
    row_oamxy();
#elif ROW == 5
    row_oamsize();
#elif ROW == 6
    row_dma();
#elif ROW == 7
    row_text();
#elif ROW == 8
    row_frame();
#elif ROW == 9
    row_worldc();
#elif ROW == 10
    row_world();
#elif ROW == 11
    row_vramc();
#elif ROW == 12
    row_vramq();
#elif ROW == 13
    row_worldo();
#elif ROW == 14
    row_hideeach();
#elif ROW == 15
    row_hiderange();
#elif ROW == 16
    row_mapcol();
#elif ROW == 17
    row_maprow();
#elif ROW == 18
    row_hide1();
#elif ROW == 19
    row_hide128();
#elif ROW == 20
    row_oamfast();
#elif ROW == 21
    row_oamattr();
#elif ROW == 22
    row_oambatch();
#elif ROW == 23 && !PVS
    row_dmasmall();
#elif ROW == 23
#error "dmasmall: PVSnesLib has no generic DMA call"
#endif
    done = 0x600D;
    while (1) {
        WaitForVBlank();
    }
    return 0;
}
