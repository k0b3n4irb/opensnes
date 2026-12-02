/*
 * The dynamic sprite engine under every size pair that has a 16x16 or a
 * 32x32 half (stress fixture).
 *
 * oamMetaDrawDyn() draws two sub-sprites (ids 0 and 1) of the small or the
 * large half of a size pair, in force blank, with no NMI work, and the
 * fixture reads what the engine left: the high-table bits of the two OAM
 * entries (size bit = bit 1 of each pair), the tile and attribute bytes, and
 * the VRAM destination of the two queued uploads.
 *
 * The rule (sprite.h, "small" lives in the second name table, uploaded at
 * vramSmall, large at vramLarge): a half that is small has size bit 0, the
 * N bit in its attribute, tiles from the second name table, VRAM dest in
 * vramSmall; a large half the opposite. Whatever the pair.
 *
 *   case  pair                 half   draws     expected
 *   c3s   OBJ_SIZE16_L32       small  16x16     small   (control)
 *   c3l   OBJ_SIZE16_L32       large  32x32     large   (control)
 *   c0l   OBJ_SIZE8_L16        large  16x16     large   (control)
 *   c4s   OBJ_SIZE16_L64       small  16x16     small   (was drawn large)
 *   c5s   OBJ_SIZE32_L64       small  32x32     small   (was drawn large)
 *
 * Direct draws (oamDynamic16Draw / oamDynamic32Draw, no metasprite): the
 * caller's attribute has no N bit (d3s, d5s) or a wrong one (d3l, large with
 * N set); the engine sets N for a small half and clears it for a large one.
 *   d3s   OBJ_SIZE16_L32  small 16x16, attr without N  -> N set
 *   d5s   OBJ_SIZE32_L64  small 32x32, attr without N  -> N set
 *   d3l   OBJ_SIZE16_L32  large 32x32, attr with N     -> N cleared
 */
#include <snes.h>

extern u8 oamQueueEntry[768];

#define VRAM_LARGE 0x0000
#define VRAM_SMALL 0x1000

static const u8 sheet[64] = { 0 };

static const MetaspriteItem two[] = {
    METASPR_ITEM(0,  0, 0, OBJ_PRIO(3)),
    METASPR_ITEM(40, 0, 1, OBJ_PRIO(3)),
    METASPR_TERM
};

/* One case's results: read by the manifest. */
#define CASE_VARS(n) \
    u16 n##_hi;   /* high table byte 0, bits 0-3: size and X bit of entries 0, 1 */ \
    u16 n##_a0;   /* attribute byte of entry 0 */ \
    u16 n##_t0;   /* tile byte of entry 0 */ \
    u16 n##_t1;   /* tile byte of entry 1 */ \
    u16 n##_d0;   /* VRAM dest of the first queued upload */ \
    u16 n##_d1;   /* VRAM dest of the second */ \
    u16 n##_q     /* bytes queued: 12 = two entries */

CASE_VARS(c3s);
CASE_VARS(c3l);
CASE_VARS(c0l);
CASE_VARS(c4s);
CASE_VARS(c5s);
CASE_VARS(d3s);
CASE_VARS(d5s);
CASE_VARS(d3l);
CASE_VARS(x8);   /* 8x8 draws then 32x32 draws under OBJ_SIZE32_L64 */
u16 x8_ref;      /* oam_dynamic_refused after the 8x8 draws: 2 */
u16 x8_ref2;     /* and after the 32x32 draws: still 2 */
u16 x8_n;        /* OAM entries used: 2 (the 32x32 only), as bytes 8 */
u16 r_done;

#define RUN(n, mode, cls) do { \
    static const OamDynamicConfig cfg = { \
        .vramLarge = VRAM_LARGE, .vramSmall = VRAM_SMALL, \
        .slotLargeInit = 0, .slotSmallInit = 0, .sizeMode = (mode), \
    }; \
    oamDynamicInit(&cfg); \
    oambuffer[0].oamrefresh = 1; \
    oamMetaDrawDyn(0, 8, 100, two, sheet, (cls)); \
    n##_hi = oamMemory[512] & 0x0F; \
    n##_a0 = oamMemory[3]; \
    n##_t0 = oamMemory[2]; \
    n##_t1 = oamMemory[6]; \
    n##_d0 = (u16)oamQueueEntry[3] | ((u16)oamQueueEntry[4] << 8); \
    n##_d1 = (u16)oamQueueEntry[9] | ((u16)oamQueueEntry[10] << 8); \
    n##_q = oamqueuenumber; \
} while (0)

extern volatile u16 oamqueuenumber;
extern u16 oamnumberperframe;

/* Direct draw, no metasprite: the caller's attribute carries no N bit (or a
 * wrong one); the engine owns that bit (small = 1, large = 0). */
#define RUND(n, mode, fn, attr) do { \
    static const OamDynamicConfig cfg = { \
        .vramLarge = VRAM_LARGE, .vramSmall = VRAM_SMALL, \
        .slotLargeInit = 0, .slotSmallInit = 0, .sizeMode = (mode), \
    }; \
    u8 i_; \
    oamDynamicInit(&cfg); \
    for (i_ = 0; i_ < 2; i_++) { \
        oambuffer[i_].oamx = 8 + 40 * i_; \
        oambuffer[i_].oamy = 100; \
        oambuffer[i_].oamframeid = i_; \
        oambuffer[i_].oamattribute = (attr); \
        oambuffer[i_].oamrefresh = 1; \
        oambuffer[i_].oamgfxaddr = (u16)(u32)sheet; \
        oambuffer[i_].oamgfxbank = (u8)((u32)sheet >> 16); \
        fn(i_); \
    } \
    n##_hi = oamMemory[512] & 0x0F; \
    n##_a0 = oamMemory[3]; \
    n##_t0 = oamMemory[2]; \
    n##_t1 = oamMemory[6]; \
    n##_d0 = (u16)oamQueueEntry[3] | ((u16)oamQueueEntry[4] << 8); \
    n##_d1 = (u16)oamQueueEntry[9] | ((u16)oamQueueEntry[10] << 8); \
    n##_q = oamqueuenumber; \
} while (0)

extern void oamDynamic16Draw(u16 id);
extern void oamDynamic32Draw(u16 id);
extern void oamDynamic8Draw(u16 id);
extern u16 oam_dynamic_refused;

int main(void)
{
    consoleInit();
    setScreenOff();
    RUN(c3s, OBJ_SIZE16_L32, OBJ_SMALL);
    RUN(c3l, OBJ_SIZE16_L32, OBJ_LARGE);
    RUN(c0l, OBJ_SIZE8_L16,  OBJ_LARGE);
    RUN(c4s, OBJ_SIZE16_L64, OBJ_SMALL);
    RUN(c5s, OBJ_SIZE32_L64, OBJ_SMALL);
    RUND(d3s, OBJ_SIZE16_L32, oamDynamic16Draw, OBJ_PRIO(3));
    RUND(d5s, OBJ_SIZE32_L64, oamDynamic32Draw, OBJ_PRIO(3));
    RUND(d3l, OBJ_SIZE16_L32, oamDynamic32Draw, OBJ_PRIO(3) | 1);
    /* mix: 8x8 is no half of OBJ_SIZE32_L64: refused, no slot taken, so the
     * 32x32 draws that follow get the slots 0 and 1 of the small half */
    RUND(x8, OBJ_SIZE32_L64, oamDynamic8Draw, OBJ_PRIO(3));
    x8_ref = oam_dynamic_refused;
    {
        u8 i_;
        for (i_ = 0; i_ < 2; i_++) {
            oambuffer[i_].oamx = 8 + 40 * i_;
            oambuffer[i_].oamrefresh = 1;
            oamDynamic32Draw(i_);
        }
    }
    x8_ref2 = oam_dynamic_refused;
    x8_n = oamnumberperframe;
    x8_d0 = (u16)oamQueueEntry[3] | ((u16)oamQueueEntry[4] << 8);
    x8_d1 = (u16)oamQueueEntry[9] | ((u16)oamQueueEntry[10] << 8);
    x8_q = oamqueuenumber;
    x8_t0 = oamMemory[2];
    x8_t1 = oamMemory[6];
    x8_hi = oamMemory[512] & 0x0F;
    r_done = 0xC0DE;
    while (1) { }
    return 0;
}
