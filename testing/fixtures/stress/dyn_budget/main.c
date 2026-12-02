/*
 * The dynamic sprite engine at its limits (stress fixture).
 *
 * Eighteen 32x32 dynamic sprites, drawn every frame, all changing frame
 * every second frame for 120 frames: about eight 512-byte frames a VBlank
 * asked of the NMI hook, a row and a column of map (64 bytes each) pushed
 * to the VRAM queue every frame and flushed right after WaitForVBlank(), as
 * a game does. Then the changes stop, the queue drains, and the VRAM of
 * every slot is read back in force blank.
 *
 * What it pins (dyn_budget.toml, and dyn_budget_pal.toml under PAL):
 *   - every VRAM DMA byte lands in the blank (`[asserts.dma]`): the hook
 *     sends what fits its VBlank budget and keeps the rest queued;
 *   - r_bad = 0: each of the sixteen slots ends with the four strips of the
 *     last frame asked of its sprite, so the entries kept for a later
 *     VBlank were neither lost nor sent out of order;
 *   - r_hid = 2: sprites 17 and 18 have no 32x32 slot (sixteen), so the
 *     engine does not draw them: their OAM entries stay hidden (Y = 240),
 *     and oam_dynamic_refused counts them.
 * Then the same load twice with overscan on (videoSetOverscan(1): the blank
 * starts at line 240, 15 lines shorter), every sprite changing frame every
 * frame (sixteen 32x32 frames a VBlank asked, more than the PAL budget
 * sends): first with the engine set up before overscan was turned on, then
 * set up again with overscan already on. Same contract: nothing outside the
 * blank, r_bad_o1 = r_bad_o2 = 0, the queue drains, and the budget the game
 * reads (oam_dynamic_budget) unchanged (r_budget_o).
 * Then, in force blank, the engine again under OBJ_SIZE8_L16 and one frame
 * of draws with no upload: 66 sprites of 16x16 (64 slots) then 70 of 8x8
 * (128 OAM entries in all). r_refused2 = 8 (2 without a 16x16 slot, 6 past
 * the OAM's 128 entries) and r_oam = 0: entry 64 is the first 8x8 sprite,
 * entry 127 the 64th, nothing written past the 128th entry.
 */
#include <snes.h>
#include <snes/vramqueue.h>

#define N 18
#define SLOTS 16
#define CHANGE_FRAMES 120
#define OVERSCAN_FRAMES 60
#define MAX_FRAMES 900
#define FRAME_BYTES 0x680

extern const u8 dbs_sheet[];
extern volatile u16 oamqueuenumber;
extern void oamDynamic16Draw(u16 id);
extern void oamDynamic8Draw(u16 id);
extern u16 oam_dynamic_budget;

/* Results, read by the manifest. */
u16 r_bad;          /* strips of slots 0-15 not on the frame asked     -> 0 */
u16 r_hid;          /* OAM entries 16 and 17 hidden at the end         -> 2 */
u16 r_frames;       /* frames until the queue was empty */
u16 r_first_bad;    /* first wrong strip: slot << 4 | strip (diagnosis) */
u16 r_refused1;     /* draws refused in the 32x32 part (2 a frame)     -> >= 2 */
u16 r_refused2;     /* draws refused in the 16x16 / 8x8 frame          -> 8 */
u16 r_oam;          /* wrong OAM entries in that frame                 -> 0 */
u16 r_budget0;      /* the default budget: 3640 NTSC, 11890 PAL */
u16 r_budget1;      /* after oamDynamicSetVBlankBudget(100): the floor -> 910 */
u16 r_bad_o1;       /* as r_bad, overscan on after oamDynamicInit      -> 0 */
u16 r_frames_o1;    /* as r_frames, the same pass */
u16 r_bad_o2;       /* as r_bad, oamDynamicInit with overscan on       -> 0 */
u16 r_frames_o2;    /* as r_frames, the same pass */
u16 r_budget_o;     /* oam_dynamic_budget after the overscan passes: the default */
u16 r_done;         /* 0xC0DE at the end */

static u8 want[N];
static const u8 map_line[64] = { 0 };

static void set_frame(u16 i)
{
    OAM_SET_GFX(i, dbs_sheet + (u16)want[i] * FRAME_BYTES);
    oambuffer[i].oamframeid = 0;
    oambuffer[i].oamrefresh = 1;
}

static u16 pending(void)
{
    u16 i;
    if (oamqueuenumber) return 1;
    for (i = 0; i < SLOTS; i++)
        if (oambuffer[i].oamrefresh) return 1;
    return 0;
}

/* One strip of a slot: 64 words of VRAM, read in force blank. */
static u16 strip_ok(u16 slot, u16 strip, u16 tag)
{
    u16 tile, addr, w, v, ok;
    tile = (u16)(((slot & 3) * 4) + ((slot >> 2) * 0x40));
    addr = (u16)(tile * 16 + strip * 0x100);
    REG_VMAIN = VMAIN_INC1;
    REG_VMADDL = (u8)addr;
    REG_VMADDH = (u8)(addr >> 8);
    v = REG_RDVRAML;                 /* the first read after the address is the prefetch */
    v = REG_RDVRAMH;
    ok = 1;
    for (w = 0; w < 64; w++) {
        v = REG_RDVRAML;
        v |= (u16)REG_RDVRAMH << 8;
        if (v != tag) ok = 0;
    }
    return ok;
}

void draw_all(void)
{
    u16 i;
    for (i = 0; i < N; i++) oamDynamicDraw(i);
}

/* Every slot read back in force blank: the strips not on the frame asked. */
static u16 bad_slots(void)
{
    u16 i, s, bad;
    bad = 0;
    r_first_bad = 0xFFFF;
    for (i = 0; i < SLOTS; i++) {
        for (s = 0; s < 4; s++) {
            if (!strip_ok(i, s, (u16)(0x8000 | ((u16)want[i] << 2) | s))) {
                if (bad == 0) r_first_bad = (u16)((i << 4) | s);
                bad++;
            }
        }
    }
    return bad;
}

/* The load, screen on: for `changes` frames every sprite changes frame on
 * the frames whose number has no bit of `every` set (1: every second frame,
 * 0: every frame), a row and a column queued each frame and flushed after
 * WaitForVBlank(); then until the queue is empty. Returns the frames run. */
static u16 load(u16 changes, u16 every)
{
    u16 i, frame, quiet;
    quiet = 0;
    for (frame = 0; frame < MAX_FRAMES; frame++) {
        WaitForVBlank();
        vramQueueFlush();
        if (frame < changes) {
            if (!(frame & every)) {
                for (i = 0; i < N; i++) {
                    want[i] = (u8)((want[i] + 1 + (i & 1)) & 3);
                    set_frame(i);
                }
            }
        } else if (!pending()) {
            if (++quiet == 4) break;     /* four VBlanks with nothing left to send */
        } else {
            quiet = 0;
        }
        vramQueuePush(map_line, 0x6000, 64, VRAM_QUEUE_ROW);
        vramQueuePush(map_line, 0x6000, 64, VRAM_QUEUE_COLUMN);
        draw_all();
    }
    return frame;
}

int main(void)
{
    u16 i;
    static const OamDynamicConfig dyn = {
        .vramLarge = 0x0000, .vramSmall = 0x1000,
        .slotLargeInit = 0, .slotSmallInit = 0,
        .sizeMode = OBJ_SIZE16_L32,
    };

    consoleInit();
    setScreenOff();
    oamDynamicInit(&dyn);
#ifndef DYN_BEFORE_FIX
    r_budget0 = oam_dynamic_budget;
#endif
    for (i = 0; i < N; i++) {
        want[i] = 0;
        oambuffer[i].oamx = (s16)(i * 12);
        oambuffer[i].oamy = (s16)((i & 7) * 24 + 8);
        oambuffer[i].oamattribute = OBJ_PRIO(3);
        set_frame(i);
    }
    draw_all();
    oamDynamicDrainQueue();
    setScreenOn();

    r_frames = load(CHANGE_FRAMES, 1);

    /* One more frame's draws, read before the NMI's end of frame hides
     * whatever this frame did not draw: entries 16 and 17 must not be drawn. */
    draw_all();
    r_hid = 0;
    if (oamMemory[16 * 4 + 1] == OBJ_HIDE_Y) r_hid++;
    if (oamMemory[17 * 4 + 1] == OBJ_HIDE_Y) r_hid++;
    WaitForVBlank();
    setScreenOff();
#ifdef DYN_BEFORE_FIX
    r_refused1 = 0;
#else
    r_refused1 = oam_dynamic_refused;
#endif
    r_bad = bad_slots();

    /* Overscan, turned on after oamDynamicInit(): the hook reads it at each
     * VBlank. Every sprite changes frame every frame. */
    videoSetOverscan(1);
    setScreenOn();
    r_frames_o1 = load(OVERSCAN_FRAMES, 0);
    WaitForVBlank();
    setScreenOff();
    r_bad_o1 = bad_slots();

    /* The engine set up again, overscan already on. */
    oamDynamicInit(&dyn);
    for (i = 0; i < N; i++) set_frame(i);
    draw_all();
    oamDynamicDrainQueue();
    setScreenOn();
    r_frames_o2 = load(OVERSCAN_FRAMES, 0);
    WaitForVBlank();
    setScreenOff();
    r_bad_o2 = bad_slots();
#ifndef DYN_BEFORE_FIX
    r_budget_o = oam_dynamic_budget;
#endif
    videoSetOverscan(0);

    /* One frame of 16x16 and 8x8 draws, no upload, all before any NMI end
     * of frame (force blank, no WaitForVBlank: the NMI does no VBlank work).
     * Sprite i is at x = i; the 8x8 draws reuse ids 0-69. */
    {
        static const OamDynamicConfig dyn8 = {
            .vramLarge = 0x0000, .vramSmall = 0x1000,
            .slotLargeInit = 0, .slotSmallInit = 0,
            .sizeMode = OBJ_SIZE8_L16,
        };
        u8 ext[32];
        oamDynamicInit(&dyn8);
        for (i = 0; i < 70; i++) {
            oambuffer[i].oamx = (s16)i;
            oambuffer[i].oamy = 100;
            oambuffer[i].oamrefresh = 0;
        }
        for (i = 0; i < 66; i++) oamDynamic16Draw(i);
        for (i = 0; i < 70; i++) oamDynamic8Draw(i);
        for (i = 0; i < 32; i++) ext[i] = oamMemory[512 + i];
#ifdef DYN_BEFORE_FIX     /* the proof against the engine before its bound */
        r_refused2 = 0xFFFF;
#else
        r_refused2 = oam_dynamic_refused;
#endif
        r_oam = 0;
        if (oamMemory[64 * 4] != 0) r_oam++;        /* the first 8x8 draw, id 0 */
        if (oamMemory[127 * 4] != 63) r_oam++;      /* the 64th, id 63 */
        /* the high table: 16x16 large for entries 0-63 (size bit set), 8x8
         * small for 64-127; every x < 256, so no X bit */
        for (i = 0; i < 32; i++)
            if (ext[i] != (i < 16 ? 0xAA : 0x00)) r_oam++;
#ifndef DYN_BEFORE_FIX
        oamDynamicSetVBlankBudget(100);  /* below one 32x32 frame: raised to it */
        r_budget1 = oam_dynamic_budget;
#endif
    }
    r_done = 0xC0DE;
    while (1) { }
    return 0;
}
