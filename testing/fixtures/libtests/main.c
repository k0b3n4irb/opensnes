/*
 * Library runtime-assertion fixture — exercises lib/source functions with
 * known vectors and stores the results in WRAM globals, which the harness
 * (test_libtest.py, via `luna state --assert`) checks against expected
 * values. Static checks and the visual-regression hash can't prove a
 * return value or a bounds guard; only an execution check can.
 *
 * Current coverage:
 *   - math: div16/mod16 (bounded long division), mul16, sqrt16,
 *     fixMul/fixDiv/fixLerp (8.8) and fix32Mul/fix32Div (16.16) — L2b
 *   - text: cursor row wrap — printing past row 31 must wrap to row 0
 *     instead of writing past tilemapBuffer[2048] into the RAM sections
 *     that follow it (text_config is the first casualty pre-fix)
 *   - anim: tick sequencing (loop wrap, once-hold + finished flag,
 *     continue-if-same vs switch semantics, stopped -> ANIM_NONE)
 *
 * Globals live in bank $00 WRAM (< $2000), so `--assert 00:<off>=<bytes>`
 * reads them. Values are little-endian.
 */
/* This fixture calls deprecated functions ON PURPOSE: as long as they are
 * shipped they keep their vectors. Silence the clang pre-pass for them. */
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif

#include <snes.h>
#include <snes/anim.h>
#include <snes/math.h>
#include <snes/text.h>
#include <snes/audio.h>
#include <snes/fixed32.h>
#include <snes/collision.h>
#include <snes/window.h>
#include <snes/sram.h>
#include <snes/interrupt.h>
#include <snes/input.h>
#include <snes/object.h>
#include <snes/scene.h>
#include <snes/colormath.h>
#include <snes/mosaic.h>
#include <snes/profile.h>
#include <snes/registers.h>
#include <snes/tile.h>
#include <snes/apu.h>
#include <snes/string.h>
#include <snes/vramqueue.h>

/* the VRAM upload queue (issue #165): entries before, after, free */
u16 r_vq[4];
/* vramQueuePushSprite: one 16x16 frame = two strips of 64 bytes */
u16 r_vqs[8];
static FAR u8 vq_sheet[576];
/* vramQueueCost: bytes + 80 an entry, emptied by the flush, saturated */
u16 r_vqc[8];
/* vramQueueFlushUntil: a cut in the middle, what is left kept in order */
u16 r_vqu[8];
u16 r_vqw[6];     /* vramQueuePushWithin: fits exactly, does not fit, full queue, saturation; no refusal counted */
u16 r_vqsw[9];    /* vramQueuePushSpriteWithin: fits exactly (16x16, 32x32), does not fit, queue too small, saturation, under 8 px; no refusal counted */
u16 r_vqref[2];   /* vram_queue_refused since the sprite refusals: 2, then 3 after the full queue */
u16 r_vqcap;      /* entries pushed before the queue refused one -> 40 */

/* --- math vectors --- */
u16 r_div_a;    /* div16(100, 7)    -> 14 */
u16 r_mod_a;    /* mod16(100, 7)    -> 2 */
u16 r_div_max;  /* div16(65535, 1)  -> 65535 (worst case of the old O(quotient) loop) */
u16 r_div_zero; /* div16(42, 0)     -> 0 (documented contract) */
u16 r_mod_zero; /* mod16(42, 0)     -> 0 (documented contract) */
u16 r_mul;      /* mul16(123, 45)   -> 5535 */
/* 32-bit products (tcc_mul32): two u16 (both high words zero, the short path),
 * then a u32 with a high half on either side (all ten partial products).
 * volatile operands: nothing is folded by the compiler. */
volatile u32 mu_a, mu_b;
u32 r_mul32[8];   /* 65535*65535, 0*1234, 256*256, 40000*3, 65536*1, 1*65536, 70000*70000, 123456*3 */
/* the non-blocking fade (fadeStart / fadeStep / fadeRunning), brightness read from its shadow:
 * [0] running after fadeStart(FADE_OUT, 2) -> 1, [1] its first level -> 15,
 * [2] calls of fadeStep() that return 1 -> 31 (16 x 2 - 1), [3] running after -> 0,
 * [4] the last level -> 0, [5] fadeStart(FADE_IN, 0) -> 15 at once, [6] its fadeStep() -> 0,
 * [7] brightness after 5 calls of fadeStep() of fadeStart(FADE_IN, 1) -> 5 */
u16 r_fade[8];
u16 r_sqrt;     /* sqrt16(144)      -> 12 */

/* --- fixed-point vectors (gaps review L2b, 2026-09-14): fixMul, fixDiv,
 * fixLerp (8.8) and fix32Mul, fix32Div (16.16) had no runtime assert —
 * the a7 / c_features ROMs prove the compiler's arithmetic, these prove
 * the lib's. Signs, fractions and the documented zero-divisor contract. */
u16 r_fmul_a;    /* fixMul(FIX(2), 128)         -> 1.0  = 0x0100 */
u16 r_fmul_neg;  /* fixMul(FIX(-3), FIX(2))     -> -6.0 = 0xFA00 */
u16 r_fmul_frac; /* fixMul(1.5, 1.5)            -> 2.25 = 0x0240 */
u16 r_fmul_nn;   /* fixMul(FIX(-1), FIX(-1))    -> 1.0  = 0x0100 */
u16 r_fdiv_a;    /* fixDiv(FIX(100), FIX(5))    -> 20.0 = 5120 */
u16 r_fdiv_frac; /* fixDiv(FIX(1), FIX(4))      -> 0.25 = 64 */
u16 r_fdiv_neg;  /* fixDiv(FIX(-6), FIX(2))     -> -3.0 = 0xFD00 */
u16 r_fdiv_zero; /* fixDiv(FIX(7), 0)           -> 0 (documented contract) */
u16 r_lerp_mid;  /* fixLerp(FIX(0), FIX(100), 128) -> 50.0 = 12800 */
u16 r_lerp_t0;   /* fixLerp(FIX(10), FIX(20), 0)   -> 10.0 = 2560 */
u16 r_lerp_down; /* fixLerp(FIX(20), FIX(10), 128) -> 15.0 = 3840 (negative delta) */
u16 r_lerp_t255; /* fixLerp(FIX(0), FIX(100), 255) -> 25600*255/256 = 25500 */
u32 r_f32mul;    /* fix32Mul(FIX32(3), FIX32(2))   -> 6.0  = 0x00060000 */
u32 r_f32mul_n;  /* fix32Mul(FIX32(-3), FIX32(2))  -> -6.0 = 0xFFFA0000 */
u32 r_f32mul_f;  /* fix32Mul(1.5, 1.5)             -> 2.25 = 0x00024000 */
u32 r_f32div;    /* fix32Div(FIX32(6), FIX32(2))   -> 3.0  = 0x00030000 */
u32 r_f32div_n;  /* fix32Div(FIX32(-6), FIX32(2))  -> -3.0 = 0xFFFD0000 */
u32 r_f32div_f;  /* fix32Div(FIX32(1), FIX32(4))   -> 0.25 = 0x00004000 */
u32 r_f32div_r;  /* fix32Div(FIX32(1), FIX32(3))   -> 0x00005555 (65536/3 truncated) */
static volatile fixed fx_half = 128, fx_15 = 0x0180;
static volatile fixed32 f32_15 = 0x00018000l;

/* --- NMI-context math vectors (#113) --- */
/* The C operators below run inside an nmiSet callback, where the
 * hardware mul/div unit reads garbage (auto-joypad window) — the
 * runtime must take its software path (in_nmi_ctx gate). Operands are
 * volatile so cproc can't constant-fold the ops away. Pre-fix, r_nmi_mul
 * read 0. */
/* regression pin for opensnes#114: an explicit (s16) cast of an
 * unsigned-derived operand must produce a SIGNED division. Pre-fix the
 * stale look-through-casts heuristic emitted __div16 (unsigned):
 * -30000/49 read 725 instead of -612. */
u16 r_sdiv_cast; /* (s16)-30000 / (s16)(op|1), op=49 -> -612 = 0xFD9C */

u16 r_nmi_mul;  /* 123 * 673 in callback -> 82779 & 0xFFFF = 17243 */
u16 r_nmi_div;  /* 33000 / 7 in callback -> 4714 (8-bit-divisor path) */
u16 r_nmi_mod;  /* 33000 % 7 in callback -> 2 */
static volatile u16 sdiv_op = 49;
static volatile u16 nmi_op_a = 123, nmi_op_b = 673;
static volatile u16 nmi_op_c = 33000, nmi_op_d = 7;
static volatile u8 nmi_math_done;

static void nmiMathProbe(void) {
    if (nmi_math_done) return;
    r_nmi_mul = nmi_op_a * nmi_op_b;
    r_nmi_div = nmi_op_c / nmi_op_d;
    r_nmi_mod = nmi_op_c % nmi_op_d;
    nmi_math_done = 1;
}

/* --- text overflow sentinels --- */
u8 s_map_width; /* text_config.map_width after 40 printed rows -> 32.
                 * Pre-fix, rows 32+ wrote past tilemapBuffer into whatever
                 * RAM section the linker placed next (layout-dependent). */
u8 s_cursor_y;  /* textGetY() after 40 newlines -> 8 (40 wraps to 40-32).
                 * The deterministic sentinel: pre-fix this read 40. */

/* --- anim vectors (see clip definitions in main) --- */
u16 r_anim_loop;    /* LOOP {10,20,30} speed 2, 7 ticks -> wrapped back to 10 */
u16 r_anim_once;    /* ONCE {5,6} speed 1, 5 ticks -> holds 6 */
u16 r_anim_done;    /* animDone after the above -> 1 */
u16 r_anim_switch;  /* play A, tick, play B -> B's frame 0 = 77 */
u16 r_anim_cont;    /* play A, tick x3 (frame 1), play A again (no-op),
                     * tick -> still frame 1 value 20 (continue-if-same) */
u16 r_anim_stop;    /* tick on a zero-init player -> ANIM_NONE (0xFFFF) */

/* --- regression pin for opensnes#99 (FIXED): u8 RMW through a pointer,
 * then re-read --- `p->f--; if (p->f == 0)` used to miscompile: the
 * post-store re-read reloaded the address in 8-bit accumulator mode
 * (stale high byte). Minimal pin: decrement 3 from 2 -> the ==0 branch
 * must be taken exactly once. A normal PASS vector since the qbe fix.
 * Faithful skeleton of animTick's shape: indexed deref through a struct
 * pointer field, an 8-bit flag test, then the u8 RMW + re-read.
 * CRITICAL trigger: the probe struct must live on the STACK ($01xx) —
 * the bad reload only corrupted the address high byte, so a zero-page
 * static ($00xx) masked the bug. */
typedef struct { const u16 *tab; u8 idx; u8 cnt; u8 fl; u8 rsv; } RmwProbe;
static const u16 rmw_tab[3] = { 100, 200, 300 };
static u16 rmw_step(RmwProbe *q) {
    u16 out = q->tab[q->idx];
    if (q->fl & 1) return out;
    q->cnt--;
    if (q->cnt == 0) {
        q->idx = q->idx + 1;
        q->cnt = 2;
    }
    return out;
}
u16 r_rmw_u8;  /* 3 steps from {idx0,cnt2}: 100,100,200 -> expected 200 */

/* --- map module: #103 regression pin — the collision getters called
 * FROM C. metatilesprop/mapadrrowlut/maptile_L1* live at $7E:3000+
 * (above the WRAM mirror); the getters used to read them with the
 * caller's DB ($00 from C) -> open bus. Real tmx2snes data (shared
 * with examples/maps/map_scroll), pinned in bank 2 (B1 path).
 * Expected values host-parsed from the committed blobs:
 * entry(1280,200) = tile 518 (the wall under a roof), b16[518] = 0xFF00
 * (T_SOLID); (0,0) -> 0, the sky. The map is map_scroll's rooftops since
 * 2026-10-19 (it was PVSnesLib's level, tile 21 at (1280,80)). */
extern u8 mapdata[];     /* BG1.m16        (data.asm, bank 2) */
extern u8 tilesetdef[];  /* rooftops.t16 */
extern u8 tilesetatt[];  /* rooftops.b16 */
u16 r_map_tile;   /* mapGetMetaTile(1280,200)     -> 518    */
u16 r_map_prop;   /* mapGetMetaTilesProp(1280,200) -> 0xFF00 */
u16 r_map_prop0;  /* mapGetMetaTilesProp(0,0)     -> 0      */

/* --- map tables and map in WRAM (2026-12-01): the console cannot DMA from
 * WRAM into the WRAM data port ($2180), so mapLoad copies a WRAM table with
 * the CPU. Three loads, each with contents no earlier load had, the first
 * one before any map load of this ROM (a stale buffer cannot pass):
 * (P) both tables in plain C RAM (the low mirror), the map in ROM (mapgen);
 * (L) the map in plain C RAM (one row), the tables in ROM;
 * (F) the walk below: map and tile table in FAR RAM ($7E), property table in
 *     bank $7F (data.asm); map_window_fails checks the streamed VRAM.
 * Before the fix, (P) and (F) read back zeros or the previous load's tables
 * (luna strict: R6, DMA source in WRAM with destination $2180). */
static u16 mr_low_tiles[4];   /* (P) plain RAM, read past its end (documented) */
static u16 mr_low_props[4];
static u16 mr_low_map[3 + 32];  /* (L) 256 x 8 px: header, then one row */
static FAR u16 mr_far_map[3 + 80 * 40];  /* (F) the formula map of mapgen */
static FAR u16 mr_far_tiles[2048];        /* (F) mapgen_tiles' formula */
extern FAR u16 mr_f7_props[];             /* (F) 1024 words in bank $7F */
u16 r_mram_p[5];  /* (P) prop (0,0), (488,88), (336,184); VRAM $6800; tile (0,0) */
u16 r_mram_l[6];  /* (L) tile (0,0), prop (0,0), tile (40,0); VRAM $6800, $6805;
                   * the map bank the engine kept: $7E for the low mirror */
extern FAR u8 maptile_L1b;   /* map.asm internal, read to pin that rule */
u16 r_mram_f[4];  /* (F) prop (0,0), (488,88); tile (8,0); prop at the walk's end */

static u16 mr_vram_word(u16 addr)
{
    u16 w;
    REG_VMAIN = 0x80;
    REG_VMADDL = addr & 0xFF;
    REG_VMADDH = addr >> 8;
    w = REG_RDVRAML;
    w |= (u16)REG_RDVRAMH << 8;
    return w;
}

/* --- audio v2 (phase 1): driver boot + command round-trips.
 * r_audio_ready proves the whole chain: IPL boot, driver upload,
 * execute, PING handshake (seq-bit command + echo-ack). The setters
 * after it are WRAM-silent — their DSP effect is asserted by the
 * spc-dump probe (probes/audio_v2.py), not here. */
u16 r_audio_ready;  /* audioIsReady() after audioInit() -> 1   */
u16 r_audio_vol;    /* audioGetVolume() after SetVolume(100) -> 100 */

/* audio v2 phase 2: the sample pipeline end-to-end. The 9-byte beep
 * (data.asm) is streamed into ARAM via LOAD_SIZE/LOAD/DIR_SET, then
 * keyed on. ARAM/DSP side asserted by probes/audio_v2.py. */
extern u8 beep_brr[];
static const u8 big_brr[513] = { 0 };   /* 57 silent BRR blocks: a load whose last index byte is 0 */
u16 r_audio_load;   /* audioLoadSample(0, beep, 9, 0) -> AUDIO_OK (0)  */
u16 r_audio_load513; /* audioLoadSample(1, 513 bytes, 513, 0): the last index byte is 0
                      * (513 = 2 x 256 + 1) — the end-of-stream race (until 2026-10-03:
                      * AUDIO_ERR_TIMEOUT and a hung driver) -> AUDIO_OK (0) */
u16 r_audio_load512; /* 512 bytes: the last index byte is $FF, the value the end mark
                      * usually has — the driver then marks the end with $7F
                      * (2026-10-10) -> AUDIO_OK (0) */
u16 r_audio_load770; /* 770 patterned bytes: 256 three-byte exchanges (the count's low byte
                      * is 0) and a two-byte tail; their content is asserted in ARAM by
                      * testing/manifests/lib_audio_stream.toml */
u16 r_audio_load10;  /* 10 bytes: three exchanges and a one-byte tail */
static u8 FAR pat_brr[770];   /* FAR: the plain RAM band of this ROM is nearly full */
u16 r_audio_phase;  /* failures over 400 consecutive 9-byte loads, under a
                     * vblank callback of a few thousand master cycles -> 0. Each load
                     * ends on the end-of-stream handshake at another phase of
                     * the frame: until 2026-10-10 an NMI taken while the driver
                     * showed the last echo (about 40 of its cycles) made the
                     * load time out, and every load after it */
u16 r_audio_free;   /* audioGetFreeMemory() with no echo configured -> 0xFFC0-0x0B00-9 = 0xF4B7 */
u16 r_audio_free_echo; /* after audioSetEcho(3): the ring is the top 6 KB under $FF00 -> 0xE700-0x0B00-9 = 0xDBF7 */
u16 r_audio_addr;   /* AudioSample.spcAddress of slot 0 -> 0x0B00       */
u16 r_audio_voice;  /* audioPlaySampleEx(...) -> voice 0 (round-robin)  */

/* audio v2 phase 3: echo config + live voice-state readback. Echo DSP
 * registers (ESA/EDL/EFB/EVOL/FIR0/EON) asserted by the spc-dump
 * probe; here we assert the one DSP->CPU read path. */
u16 r_audio_active; /* GetVoiceState(0).active while the beep loops -> 1 */

/* --- L2c (gaps review, 2026-09-15): the lib surface no example calls.
 * collision.h (8/10 never executed), sram.h, interrupt.h's IRQ path and
 * the console region/vblank getters get execution asserts here; the
 * window module's effect is asserted on luna's PPU register view
 * (test_libtest.py reads `luna state` JSON: windows, w12sel, ...). */

/* collision: pure functions, known geometry */
u16 r_col_rect;     /* collideRect({10,10,16,16},{20,20,16,16})  -> 1 */
u16 r_col_rect_no;  /* collideRect(a,{30,10,8,8}) (a.right=26<=30) -> 0 */
u16 r_col_pt_in;    /* collidePoint(15,15,&a)                    -> 1 */
u16 r_col_pt_edge;  /* collidePoint(26,15,&a) (x == right)       -> 0 */
u16 r_col_ex;       /* collideRectEx(a,b,&ox,&oy)                -> 1 */
u16 r_col_ex_ox;    /* ox: exit-right 6 < exit-left 26 -> -6      = 0xFFFA */
u16 r_col_ex_oy;    /* oy: same on Y                              = 0xFFFA */
u16 r_col_ex_no;    /* collideRectEx(a,c,...) -> 0, ox = oy = 0 */
u16 r_col_ex_no_ox;
u16 r_col_tile;     /* collideTile(8,8,map4x4,4)   -> map[1][1] = 1 */
u16 r_col_tile0;    /* collideTile(0,0,map,4)      -> 0 */
u16 r_col_tile_neg; /* collideTile(-1,5,map,4)     -> 1 (off-map is solid) */
u16 r_col_tile_far; /* collideTile(40,0,map,4)     -> 1 (tileX 5 >= width) */
u16 r_col_tile16;   /* collideTileEx(16,16,map,4,16) -> map[1][1] = 1 */
u16 r_col_tile8x;   /* collideTileEx(24,16,map,4,8)  -> map[2][3] = 2 */
u16 r_col_rtile0;   /* collideRectTile({0,0,8,8})   -> corners all 0 -> 0 */
u16 r_col_rtile1;   /* collideRectTile({4,4,8,8})   -> (11,11) hits [1][1] -> 1 */
u16 r_rect_x, r_rect_y, r_rect_w, r_rect_h; /* rectInit(&r,5,6,7,8) */
u16 r_rect_px, r_rect_py;                   /* rectSetPos(&r,-3,9) -> 0xFFFD, 9 */
u16 r_rect_cx, r_rect_cy;                   /* rectGetCenter(&a) -> 18, 18 */
u16 r_rect_in;      /* rectContains({12,12,4,4}, &a) -> 1 */
u16 r_rect_out;     /* rectContains(&a, {12,12,4,4}) -> 0 */
static const u8 col_map[16] = {
    0, 0, 0, 0,
    0, 1, 0, 0,
    0, 0, 0, 2,
    3, 0, 0, 0,
};

/* sram: bank $70 round trip (USE_SRAM=1 in the Makefile) */
static u8 save_buf[16];   /* i*3+1 */
u8 load_buf[16];
u8 load_buf2[8];
u16 r_sram_rt;      /* bytes equal after sramSave/sramLoad(16)     -> 16 */
u16 r_sram_off;     /* sramSaveOffset/LoadOffset(8 @ 0x100): [7]  -> 22 */
u16 r_sram_off0;    /*                                       [0]  -> 1 */
u16 r_sram_rom0;    /* sramSaveOffset from ROM bank $00 ($00:FFC0, the header title "LIB RUNTIME TEST"), read back: [0] -> 0x4C 'L' (the bank-0 fast path copied WRAM $7E:FFC0 until 2026-10-04) */
u16 r_sram_ck;      /* sramChecksum(save_buf,16) = XOR(1,4,..,46) -> 32 */
u16 r_sram_ck0;     /* sramChecksum(save_buf,0)                   -> 0 */
u16 r_sram_clear;   /* OR of 16 bytes reloaded after sramClear(16) -> 0
                     * (pre-fix 0x0F: the loop stored the offset, not 0) */

/* interrupt: V-timer IRQ counted by the raw handler in data.asm */
volatile u16 irq_count;
u16 r_irq_a;        /* irqSet + VTIMER 100, 10 frames        -> 10 */
u16 r_irq_b;        /* irqDisable, 3 more frames             -> 10 */
u16 r_irq_c;        /* irqSet (far handler) + H|V timer, 2 frames -> 12 */
u16 r_irq_d;        /* irqClear (default handler), 2 frames  -> 12 */

/* object engine: the two behaviours fixed on 2026-09-18.
 *
 *  - The workspace write-back. An update callback that looks at another
 *    object leaves THAT object in the single workspace; the engine then
 *    copied it over the slot being updated, so the enemy silently became a
 *    copy of what it looked at. The workspace is owner-tracked now: the
 *    edit made before the peek must survive (r_obj_edit), the peeking
 *    object must keep its own type (r_obj_type), and the object peeked at
 *    must be untouched (r_obj_other).
 *  - The null-callback guard. Type 1 below is never registered. Updating an
 *    object of that type used to dispatch to $00:0000; reaching r_obj_alive
 *    at all is the assert.
 */
u16 r_obj_type;     /* peeker's type after the update   -> 0 (not 1)      */
u16 r_obj_edit;     /* peeker's yvel, set before the peek -> 0x1234       */
u16 r_obj_other;    /* the other object's yvel            -> 0x0BAD kept  */
u16 r_obj_fr_off;   /* objCollidMap1D, friction off: xvel  -> 0x0300 kept  */
u16 r_obj_fr_x;     /* friction 0x0100: xvel 0x0300       -> 0x0200       */
u16 r_obj_fr_y;     /* friction 0x0100: yvel -0x0080      -> 0 (clamped)  */
u16 r_obj_pool;     /* objNew successes after objKillAll  -> 80 (was 79)  */
u16 r_obj_calls;    /* update callback invocations        -> 1            */
u16 r_obj_alive;    /* set after objUpdateAll returns     -> 0xA11E       */
static u16 obj_peeker, obj_other;
static u16 obj_calls;

/* 2026-10-03: functions that were `inline` in their headers and are lib
 * functions now (API decision D4), plus the D3 rename of the ease pair. */
u16 r_ease;         /* easeInQuad(128) | easeOutQuad(128) << 8      -> 0xC040 (64, 192) */
u16 r_bright_get;   /* getBrightness() after setBrightness(7)       -> 7 */
u16 r_mosaic_init;  /* mosaicGetSize() after mosaicSetSize(9), mosaicInit() -> 0 */
u16 r_scope_hold;   /* scope_holddelay after scopeSetHoldDelay(30)  -> 30 */
extern u16 scope_holddelay;

/* D4 (2026-10-03): objGetCurrentId() and objKillCurrent() replace the
 * exported globals objgetid and objtokill. */
u16 r_obj_curid;    /* objGetCurrentId() == objNew()'s return      -> 1 */
u16 r_obj_type64;   /* objNew(64, ..): type past OB_TYPE_MAX        -> 0 (a handle, indexing past the tables, until 2026-10-04) */
u16 r_obj_oob_cobj; /* objCollidObj(106, 0): index past the pool    -> 0 */
u16 r_obj_oob_idx;  /* objNew after objCollidMap1D(106)/objUpdateXY(106): the free list
                       survived -> index 1 (slot 106's xvel IS objunused, the
                       free-list head: friction zeroed it until 2026-10-05) */
u16 r_obj_selfkill; /* objGetPointer(h) after its update called
                     * objKillCurrent()                            -> 0 (stale) */
u16 r_obj_kept;     /* a second object, same pass, no kill         -> non-zero */
static void objSuicideUpdate(u16 idx) {
    (void)idx;
    objKillCurrent();
}

static void objPeekUpdate(u16 idx) {
    obj_calls++;
    objWorkspace.yvel = 0x1234;        /* an edit made BEFORE the peek */
    objGetPointer(obj_other);          /* workspace now holds the other one */
    /* ...and we return without restoring it: the trap. */
}

/* --- coverage lot B (2026-09-19): public functions nothing executed. Every
 * vector asserts the function's EFFECT — a call with no observable result
 * is not a test. PPU-side effects (colormath, video, mosaic, mode7, the
 * DMA variants, oamSetTile) are asserted from luna's PPU view in
 * test_libtest.py; the rest lands in these globals. The hdma module is not
 * linked here: its wave tables take 1346 bytes of bank-$00 RAM and this
 * fixture has 1266 free — its helpers get their own fixture (lot C), which
 * also holds nmiSet. */
u16 r_fix_abs_n;    /* fixAbs(FIX(-3))                          -> 0x0300 */
u16 r_fix_abs_p;    /* fixAbs(FIX(2))                           -> 0x0200 */
u16 r_fix_clamp_lo; /* fixClamp(FIX(-9), FIX(-1), FIX(1))       -> 0xFF00 */
u16 r_fix_clamp_hi; /* fixClamp(FIX(9),  FIX(-1), FIX(1))       -> 0x0100 */
u16 r_fix_clamp_in; /* fixClamp(fx_half, FIX(-1), FIX(1))       -> 0x0080 */
u16 r_fix_sqrt;     /* fixSqrt(FIX(16))                         -> 0x0400 */
u16 r_atan_e;       /* atan2_8(dy 0,   dx 10): +X               -> 0   */
u16 r_atan_s;       /* atan2_8(dy 10,  dx 0):  +Y, down         -> 64  */
u16 r_atan_w;       /* atan2_8(dy 0,   dx -10)                  -> 128 */
u16 r_atan_n;       /* atan2_8(dy -10, dx 0)                    -> 192 */
u16 r_atan_se;      /* atan2_8(dy 10,  dx 10): the LUT's last entry, now a
                     * const table read far from an asset bank   -> 32  */
u16 r_atan_lut;     /* atan2_8(dy 5,   dx 10): mid-LUT (atan 0.5 = 26.57 deg) -> 19 */
u16 r_bg_sx;        /* bgSetScrollX(1, 300); bgGetScrollX(1)    -> 300 */
u16 r_bg_sy;        /* bgSetScrollY(1, 77);  bgGetScrollY(1)    -> 77 */
u16 r_bg_init;      /* bgInit(2) after bgSetScrollX(2, 5)       -> 0 */
u16 r_text_x;       /* textGetX after "AB" on a fresh line       -> 2 */
u16 r_text_flush;   /* tilemap_update_flag right after textFlush -> 1 */
u16 r_frame_reset;  /* frame_count right after resetFrameCount   -> 0 */
u16 r_mouse;        /* no mouse: connected|x|y|held|pressed      -> 0 */
u16 r_mouse_sens;   /* mouseSetSensitivity(0, HIGH) is deferred to the NMI, which
                     * only talks to a mouse that is there: the getter stays 0 and
                     * the request byte (mouseRequestChangeSensitivity[0], asserted
                     * by symbol) reads 0x82 */
extern u16 scope_down, scope_held;   /* crt0 words behind the scope getters */
u16 r_scope_names;  /* scopeButtonsHeld reads scope_down, scopeButtonsRepeat scope_held -> 1 */
u16 r_scope;        /* no scope: held|down|pressed|x|y|rawx|rawy -> 0 */
u16 r_scope_delay;  /* scopeSetRepeatDelay(7): scope_repdelay    -> 7 */
u16 r_obj_grav;     /* objInitGravity(0x40,0); objCollidMap in the air: yvel -> 0x40 */
u16 r_obj_air;      /* ... and tilestand in the sky (map row 2)              -> 0 */
u16 r_obj_stand;    /* objCollidMap with the object INSIDE the solid ground (y 216, rows 26-29
                     * of the map are T_SOLID across the width): tilestand -> 0xFF00.
                     * The map lives in bank $02 (data.asm): this is the read the object
                     * engine did with DB hardcoded to $00 until 2026-09-23. */
static u16 obj_ground;
u16 r_obj_refresh;  /* objRefreshAll: the refresh callback ran   -> 1 */
u16 r_obj_cobj;     /* objCollidObj, two 8x8 objects 4 px apart  -> 1 */
u16 r_obj_cobj_h;   /* objCollidObj(handle, handle) on the two objects 40 px APART: the
                     * index routines mask the id byte -> 0, plus 0x100 proving the handle
                     * had an id byte to mask -> 0x0100. (Unmasked, both offsets land in
                     * zeroed RAM past the pool and two empty boxes "touch": 0x0101.) */
u16 r_obj_cobj_no;  /* objCollidObj, 40 px apart                 -> 0
                     * (slot INDEXES, not handles: the routine shifts its
                     * arguments by 64 with no mask, so a handle's id byte
                     * lands in the offset — header fixed 2026-09-20) */
u16 r_prof_scan;    /* profileGetScanline() < 262                -> 1 */
u16 r_prof_lines;   /* profileScanlineEnd after a 200-iteration spin -> ge 1 */
u16 r_prof_lag;     /* profileGetLagFrames: reads the counter (value measured) */
u16 r_cm_layers;    /* colorMathSetLayers(BG1) after (BG2): BG1 only -> 1 */
extern u8 colormath_cgadsub;   /* the lib's CGADSUB shadow: internal, no public header declares it */
u16 r_mosaic;       /* mosaicSetSize(20) clamps: mosaicGetSize   -> 15 */
static const u8 lotb_vram[32] = {
    0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x10,
    0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90, 0xA0, 0xB0, 0xC0, 0xD0, 0xE0, 0xF0, 0x01, 0x02,
};
static const u8 lotb_pal[4]  = { 0x1F, 0x00, 0xE0, 0x03 };   /* colours 250, 251: red, green */
static const u8 lotb_pal2[4] = { 0x00, 0x7C, 0xFF, 0x7F };   /* colours 254, 255: blue, white */
/* dmaTransfer beyond CGRAM: 300 bytes from ROM (a const table, placed outside
 * bank $00) to the WRAM data port on channel 7, then 4 bytes in fixed-source
 * mode on channel 3, then a channel 8 that must do nothing. Byte i is
 * (7i + 3 + 64 (i >> 8)) & 0xFF, so byte 256 differs from byte 0. */
static const u8 dmat_src[300] = {
    0x03, 0x0A, 0x11, 0x18, 0x1F, 0x26, 0x2D, 0x34, 0x3B, 0x42, 0x49, 0x50, 0x57, 0x5E, 0x65, 0x6C,
    0x73, 0x7A, 0x81, 0x88, 0x8F, 0x96, 0x9D, 0xA4, 0xAB, 0xB2, 0xB9, 0xC0, 0xC7, 0xCE, 0xD5, 0xDC,
    0xE3, 0xEA, 0xF1, 0xF8, 0xFF, 0x06, 0x0D, 0x14, 0x1B, 0x22, 0x29, 0x30, 0x37, 0x3E, 0x45, 0x4C,
    0x53, 0x5A, 0x61, 0x68, 0x6F, 0x76, 0x7D, 0x84, 0x8B, 0x92, 0x99, 0xA0, 0xA7, 0xAE, 0xB5, 0xBC,
    0xC3, 0xCA, 0xD1, 0xD8, 0xDF, 0xE6, 0xED, 0xF4, 0xFB, 0x02, 0x09, 0x10, 0x17, 0x1E, 0x25, 0x2C,
    0x33, 0x3A, 0x41, 0x48, 0x4F, 0x56, 0x5D, 0x64, 0x6B, 0x72, 0x79, 0x80, 0x87, 0x8E, 0x95, 0x9C,
    0xA3, 0xAA, 0xB1, 0xB8, 0xBF, 0xC6, 0xCD, 0xD4, 0xDB, 0xE2, 0xE9, 0xF0, 0xF7, 0xFE, 0x05, 0x0C,
    0x13, 0x1A, 0x21, 0x28, 0x2F, 0x36, 0x3D, 0x44, 0x4B, 0x52, 0x59, 0x60, 0x67, 0x6E, 0x75, 0x7C,
    0x83, 0x8A, 0x91, 0x98, 0x9F, 0xA6, 0xAD, 0xB4, 0xBB, 0xC2, 0xC9, 0xD0, 0xD7, 0xDE, 0xE5, 0xEC,
    0xF3, 0xFA, 0x01, 0x08, 0x0F, 0x16, 0x1D, 0x24, 0x2B, 0x32, 0x39, 0x40, 0x47, 0x4E, 0x55, 0x5C,
    0x63, 0x6A, 0x71, 0x78, 0x7F, 0x86, 0x8D, 0x94, 0x9B, 0xA2, 0xA9, 0xB0, 0xB7, 0xBE, 0xC5, 0xCC,
    0xD3, 0xDA, 0xE1, 0xE8, 0xEF, 0xF6, 0xFD, 0x04, 0x0B, 0x12, 0x19, 0x20, 0x27, 0x2E, 0x35, 0x3C,
    0x43, 0x4A, 0x51, 0x58, 0x5F, 0x66, 0x6D, 0x74, 0x7B, 0x82, 0x89, 0x90, 0x97, 0x9E, 0xA5, 0xAC,
    0xB3, 0xBA, 0xC1, 0xC8, 0xCF, 0xD6, 0xDD, 0xE4, 0xEB, 0xF2, 0xF9, 0x00, 0x07, 0x0E, 0x15, 0x1C,
    0x23, 0x2A, 0x31, 0x38, 0x3F, 0x46, 0x4D, 0x54, 0x5B, 0x62, 0x69, 0x70, 0x77, 0x7E, 0x85, 0x8C,
    0x93, 0x9A, 0xA1, 0xA8, 0xAF, 0xB6, 0xBD, 0xC4, 0xCB, 0xD2, 0xD9, 0xE0, 0xE7, 0xEE, 0xF5, 0xFC,
    0x43, 0x4A, 0x51, 0x58, 0x5F, 0x66, 0x6D, 0x74, 0x7B, 0x82, 0x89, 0x90, 0x97, 0x9E, 0xA5, 0xAC,
    0xB3, 0xBA, 0xC1, 0xC8, 0xCF, 0xD6, 0xDD, 0xE4, 0xEB, 0xF2, 0xF9, 0x00, 0x07, 0x0E, 0x15, 0x1C,
    0x23, 0x2A, 0x31, 0x38, 0x3F, 0x46, 0x4D, 0x54, 0x5B, 0x62, 0x69, 0x70,
};
static FAR u8 dmat_dst[320];
FAR u16 r_dmat[8];
static u16 obj_refresh_calls;
static void objRefreshProbe(u16 idx) { (void)idx; obj_refresh_calls++; }
extern volatile u8 tilemap_update_flag;
extern volatile u16 frame_count;
extern u16 scope_repdelay;

/* fixed32: the C body that fixed32.h says it cannot use. The header and
 * lib/source/math.c both claim a qbe bug makes
 * `(u32)(s32)fixSin(angle) << 8` produce 0x00FF0000 instead of 0xFFFF0000
 * for sin(270 deg) = -1.0, and that this is why fix32Sin lives in asm.
 * These two vectors compute it both ways and compare. */
u32 r_f32sin_asm;   /* fix32Sin(192)                        -> 0xFFFF0000 */
u32 r_f32sin_c;     /* (u32)(s32)fixSin(192) << 8, in C     -> must agree */
static volatile u8 sin_angle = 192;   /* 270 degrees */

/* input: a connected pad reads as connected even with nothing pressed.
 * padIsConnected() used to reject $0000 as well as $FFFF, so an idle pad —
 * the state a pad is in almost every frame — reported unplugged. fullsnes:
 * the auto-joypad word's low nibble is the device signature and a standard
 * joypad's is 0, so an idle pad reads exactly $0000. luna attaches a pad to
 * port 1 by default and the fixture presses nothing, which is precisely the
 * case that was broken. */
u16 r_pad_conn;     /* padIsConnected(0) with no input -> 1 (TRUE was 0xFF until 2026-09-22) */
u16 r_pad_idle;     /* padHeld(0) with no input        -> 0 */
u16 r_pad_conn1;    /* padIsConnected(1): pad on port 2 -> 1; with --port2 none -> 0 */
u16 r_pad_conn4;    /* padIsConnected(4) — multitap slot, never read -> 0 */
u16 r_pad_oob;      /* padIsConnected(9) — out of range -> 0 */

/* console: region + vblank flag */
u16 r_region;       /* isPAL() -> 0 NTSC (1 under --force-region pal) */
u16 r_rng;          /* rngNext() after rngSeed(0x1234): first LFSR step        -> 0x091A */
u16 r_rng_boot;     /* first rngNext() after consoleInit, kept for the record: the seed is
                     * the latched H/V counters ^ STAT78 and moves with the instant of the
                     * latch, so it is not pinned */
u16 r_rng_boot_moved; /* that first value differs from the one the unlatched seed ($8001,
                       * until 2026-10-03) gives -> 1 */
u16 r_lerp_wide;    /* fixLerp(FIX(-64), FIX(64), 128): the 17-bit difference -> 0 (was -128.0) */
u16 r_hide_x;       /* oamHide(5): X low byte 1 (X = 257 = -255), not 0 (X = 256 counts as 0) -> 1 */
u16 r_true_one;     /* isPAL() is 0 or 1 here, and TRUE == 1             -> 1 */
u16 r_ispal;        /* isPAL()     -> 0 (1 under pal) */
u16 r_invb_in;      /* isInVBlank() right after WaitForVBlank -> 1 */
u16 r_invb_out;     /* after spinning until the flag clears   -> 0 */

extern void irqTestHandler(void);   /* data.asm, bank 0 */
extern void irqTestHandlerFar(void);/* data.asm, banks 7-1 */

/* tile (2026-09-29): the three depths of one pattern that sets every bit
 * (pixel i = i * 37 + 11), and one pixel of colour 5 (planes 0 and 2) at the
 * top-left corner of a 4bpp tile: tile[0] = tile[16] = $80, the rest 0. */
static FAR u8 t_px[64];   /* FAR: the fixture's plain RAM band is nearly full */
u8 r_tile2[16];
u8 r_tile4[32];
u8 r_tile8[64];
u8 r_tile4_dot[32];
u16 r_glyph_ok;            /* tileBlitGlyph2bpp: cases equal to the C reference */
u8 r_glyph_pin[32];        /* one case's tile and right tile, pinned outside the ROM */
/* The map engine's column and row streaming (2026-11-11): a camera walk over
 * the formula map of data.asm, each step at most one tile on each axis, with
 * mapUpdate() and mapVblank() in force blank. test_libtest.py checks every
 * tilemap word of the final visible window (33 x 29) in VRAM against the
 * formula; the walk crosses both rings' wraps. r_mapwalk: steps run. */
extern u8 mapgen[];
extern u8 mapgen_tiles[];
extern u16 map_cam_x;
extern u16 map_cam_y;
u16 r_mapwalk;
static const s8 mw_dx[] = { 1, 0, 1, -1, 0, 1 };
static const s8 mw_dy[] = { 0, 1, 0, 0, -1, 1 };
static const u8 mw_n[]  = { 34, 6, 2, 3, 2, 2 };

/* (P) then (L), before any other map load of this ROM; the screen is off */
static void mr_load_low(void)
{
    mr_low_tiles[0] = 0x2D41;
    mr_low_props[0] = 0xA5A0;
    mr_low_props[1] = 0xA5A1;
    mr_low_props[2] = 0xA5A2;
    mapLoad(mapgen, (const u8 *)mr_low_tiles, (const u8 *)mr_low_props);
    r_mram_p[0] = mapGetMetaTilesProp(0, 0);      /* id 0: 0xA5A0 */
    r_mram_p[1] = mapGetMetaTilesProp(488, 88);   /* cell 941, id 1: 0xA5A1 */
    r_mram_p[2] = mapGetMetaTilesProp(336, 184);  /* cell 1882, id 2: 0xA5A2 */
    r_mram_p[3] = mr_vram_word(0x6800);           /* entry 0 -> tiles[0]: 0x2D41 */
    r_mram_p[4] = mapGetMetaTile(0, 0);           /* 0 */
    mr_low_map[0] = 256;
    mr_low_map[1] = 8;
    mr_low_map[2] = 32 * 2;
    mr_low_map[3 + 0] = 518 | 0x8000;
    mr_low_map[3 + 5] = 3 | 0x4000;
    mapLoad((const u8 *)mr_low_map, mapgen_tiles, tilesetatt);
    r_mram_l[0] = mapGetMetaTile(0, 0);           /* 518 */
    r_mram_l[1] = mapGetMetaTilesProp(0, 0);      /* rooftops b16[518]: 0xFF00 */
    r_mram_l[2] = mapGetMetaTile(40, 0);          /* 3 */
    r_mram_l[3] = mr_vram_word(0x6800);           /* mapgen_tile(518) | 0x8000 */
    r_mram_l[4] = mr_vram_word(0x6805);           /* mapgen_tile(3) | 0x4000 */
    r_mram_l[5] = maptile_L1b;                    /* 0x7E, not the pointer's 0x00 */
}

/* (F): the walk's load */
static void mr_load_far(void)
{
    u16 k;
    /* (F): the formulas of data.asm's mapgen and mapgen_tiles, built in
     * WRAM; the property of id k is k ^ 0xC3A5 */
    mr_far_map[0] = 80 * 8;
    mr_far_map[1] = 40 * 8;
    mr_far_map[2] = 80 * 40 * 2;
    for (k = 0; k < 80 * 40; k++)
        mr_far_map[3 + k] = ((k * 37) & 0x3FF) | (((k * 5) & 15) << 10)
                            | (((k >> 3) & 3) << 14);
    for (k = 0; k < 2048; k++)
        mr_far_tiles[k] = ((k * 11) & 0x3FF) | ((k & 7) << 10)
                          | (((k >> 3) & 3) << 14);
    for (k = 0; k < 1024; k++)
        mr_f7_props[k] = k ^ 0xC3A5;
    mapLoad((const u8 *)mr_far_map, (const u8 *)mr_far_tiles, (const u8 *)mr_f7_props);
    r_mram_f[0] = mapGetMetaTilesProp(0, 0);      /* id 0: 0xC3A5 */
    r_mram_f[1] = mapGetMetaTilesProp(488, 88);   /* id 1: 0xC3A4 */
    r_mram_f[2] = mapGetMetaTile(8, 0);           /* cell 1: id 37 */
}

u16 r_done;     /* 0xBEEF once every assignment above has executed */

DECLARE_ANIM_CLIP(clip_a, ANIM_LOOP, 2, 10, 20, 30);
DECLARE_ANIM_CLIP(clip_b, ANIM_LOOP, 1, 77, 88);
DECLARE_ANIM_CLIP(clip_once, ANIM_ONCE, 1, 5, 6);

/* --- bank-byte chantier (API audit 2026-09-20): functions that were handed
 * a far pointer and dropped its bank. Every vector puts its data where the
 * SDK puts const data by default — outside bank $00 — and uses values that
 * differ from each other and from zero. */
volatile u16 irq_count_far;
u16 r_bank_irq;      /* plain irqSet on a handler in banks 7-1, 4 frames  -> 4 */
u16 r_bank_irq_bk;   /* that handler is outside bank $00                   -> 1 */
u16 r_bank_sram;     /* const template -> SRAM @0x300 -> RAM: equal bytes -> 16 */
u16 r_sram_edge;     /* sramSaveOffset(tpl, 8, 0x1FF8): ends exactly at 8 KB        -> SRAM_OK (0) */
u16 r_sram_range;    /* sramSaveOffset(tpl + 8, 16, 0x1FF8): 8 bytes too far        -> SRAM_ERR_RANGE (1) */
u16 r_sram_kept;     /* ... and wrote nothing: the 8 edge bytes still match         -> 8 */
u16 r_sram_ldrange;  /* sramLoadOffset(.., 16, 0x1FF8): code | buf[0] << 8, buffer untouched -> 0x5A01 */
u16 r_sram_wrap;     /* sramSaveOffset(tpl, 16, 0xFFF8): offset + size wraps 64 KB  -> 1 */
u16 r_bank_ck;       /* sramChecksum(const template) = XOR(0xA1..0xB0)    -> 0x10 */
u16 r_crect_hit;     /* collideRect on two `static const Rect` (asset bank)  -> 1 */
u16 r_crect_miss;    /* ... against a const Rect 100 px away                -> 0 */
u16 r_crect_cx;      /* rectGetCenter of the const {10,20,16,8}: cx         -> 18 */
u16 r_crect_cy;      /*                                          cy         -> 24 */
u16 r_crect_bk;      /* the const Rect really is outside bank $00           -> 1 */
static const Rect c_ra = { 10, 20, 16, 8 };
static const Rect c_rb = { 20, 24, 16, 8 };
static const Rect c_rc = { 110, 20, 16, 8 };
u16 r_getptr_live;   /* objGetPointer(live handle): slot + 1                 -> 2 (slot 1) */
u16 r_getptr_stale;  /* objGetPointer(handle of a killed object)            -> 0 */
u16 r_scene_push;    /* scenePush successes on an empty 8-deep stack        -> 8 */
u16 r_scene_full;    /* the ninth scenePush                                 -> 0 */
u16 r_scene_pop;     /* scenePop with 8 scenes stacked                      -> 1 */
static void sceneNop(void) {}
static const Scene lot_scene = { 0, sceneNop };
u16 r_f32div_zero;   /* fix32Div(FIX32(7), 0): the family convention        -> 0 */
u16 r_bank_tpl_bk;   /* the template is outside bank $00                   -> 1 */
static const u8 save_tpl[16] = {
    0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8,
    0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF, 0xB0,
};
static const u8 oam_rom[8] = {              /* sprites 0 and 1, from ROM */
    0x4D, 0x58, 0x5A, 0x31,
    0x21, 0x43, 0x65, 0x07,
};
u8 bank_load[16];

static void coverage_bank_bytes(void) {
    u8 i;

    irq_count_far = 0;
    irqSet((void *)irqTestHandlerFar);
    irqSetVTimer(120);
    WaitForVBlank();
    irqEnable(IRQ_VTIMER);
    for (i = 0; i < 4; i++) WaitForVBlank();
    irqDisable();
    irqClear();
    r_bank_irq    = irq_count_far;
    r_bank_irq_bk = ((u8)((u32)(void *)irqTestHandlerFar >> 16) != 0) ? 1 : 0;

    for (i = 0; i < 16; i++) bank_load[i] = 0x55;
    sramSaveOffset(save_tpl, 16, 0x300);
    sramLoadOffset(bank_load, 16, 0x300);
    r_bank_sram = 0;
    for (i = 0; i < 16; i++) if (bank_load[i] == save_tpl[i]) r_bank_sram++;
    r_bank_ck     = sramChecksum(save_tpl, 16);
    /* bounds (2026-09-21): the fixture declares 8 KB (SRAM_SIZE default) */
    r_sram_edge  = sramSaveOffset(save_tpl, 8, 0x1FF8);
    r_sram_range = sramSaveOffset(save_tpl + 8, 16, 0x1FF8);
    for (i = 0; i < 16; i++) bank_load[i] = 0x5A;
    r_sram_ldrange = sramLoadOffset(bank_load, 16, 0x1FF8);
    r_sram_ldrange |= (u16)bank_load[0] << 8;
    sramLoadOffset(bank_load, 8, 0x1FF8);
    r_sram_kept = 0;
    for (i = 0; i < 8; i++) if (bank_load[i] == save_tpl[i]) r_sram_kept++;
    r_sram_wrap  = sramSaveOffset(save_tpl, 16, 0xFFF8);
    {
        u16 h0, h1;
        objInitEngine();
        h0 = objNew(0, 8, 8);                  /* slot 0 */
        h1 = objNew(0, 24, 8);                 /* slot 1 */
        r_getptr_live = objGetPointer(h1);
        objKill(h1);
        r_getptr_stale = objGetPointer(h1);
        (void)h0;
        r_scene_push = 0;
        for (i = 0; i < 8; i++) if (scenePush(&lot_scene)) r_scene_push++;
        r_scene_full = scenePush(&lot_scene) ? 1 : 0;
        sceneReplace(&lot_scene);
        r_scene_pop = scenePop() ? 1 : 0;
    }
    {
        s16 ccx, ccy;
        r_crect_hit  = collideRect(&c_ra, &c_rb);
        r_crect_miss = collideRect(&c_ra, &c_rc);
        rectGetCenter(&c_ra, &ccx, &ccy);
        r_crect_cx = (u16)ccx;
        r_crect_cy = (u16)ccy;
        r_crect_bk = ((u8)((u32)(const void *)&c_ra >> 16) != 0) ? 1 : 0;
    }
    {
        u32 q = (u32)fix32Div(FIX32(7), 0);
        r_f32div_zero = (u16)(q | (q >> 16));   /* every bit of the result */
    }
    r_bank_tpl_bk = ((u8)((u32)(const void *)save_tpl >> 16) != 0) ? 1 : 0;
}

/* --- coverage lot C (2026-09-20): audio v2 stop/unload, two sprite helpers,
 * consoleInitEx. Runs last: it silences the voice the audio block left
 * playing (audio_v2.toml asserts DSP registers, not liveness). */
u16 r_aud_init;      /* audioInit()                                     -> AUDIO_OK (0) */
u16 r_apu_boot_again; /* apuWaitBoot() once the driver runs (no IPL any more): returns 1
                       * within about seven frames instead of waiting for ever -> 1 */
u16 r_aud_badvoice;  /* audioSetVoiceVolume(9, ...): voice out of range -> AUDIO_ERR_INVALID_ID (2) */
u16 r_aud_badstop;   /* audioStopVoice(8)                               -> 2 */
u16 r_aud_vset_bad;  /* audioSetVoiceVolumePitch(8, ...): no such voice     -> 2 */
u16 r_aud_setvol;    /* audioSetVolume(100): the command was accepted   -> 0 */
u16 r_aud_noplay;    /* audioPlaySample(63), a slot never loaded        -> AUDIO_VOICE_NONE (0xFF) */
u16 r_aud_on;        /* audioPlaySampleOn(6, 0, 100, CENTER, 0x1A2B): the voice asked for -> 6 */
u16 r_aud_on_bad;    /* audioPlaySampleOn(8, ...): no such voice                   -> AUDIO_VOICE_NONE (0xFF) */
u16 r_aud_on_rr;     /* the explicit voice did not advance the round-robin: next Ex -> 1 */
u16 r_aud_v0_live;   /* voice 0 before the stop: active              -> 1 */
u16 r_aud_v0_stop;   /* audioStopVoice(0), 6 frames later: active    -> 0 */
u16 r_aud_v1_live;   /* voice 1, started meanwhile, still active     -> 1 */
u16 r_aud_all_stop;  /* audioStopAll(), 6 frames later: voice 1      -> 0 */
u16 r_aud_unload;    /* audioGetSampleInfo(0) after audioUnloadSample -> AUDIO_ERR_NOT_LOADED (3) */
u16 r_aud_unfree;    /* audioGetFreeMemory(): LIFO reclaim gave the 9 bytes back -> 0xE700-0x0B00 = 0xDC00 (echo ring of delay 3) */
extern u8 oamMemory[];   /* crt0's OAM shadow ($7E:0300, mirrored in bank $00), read back here only */
u16 r_lerp_t256;     /* fixLerp(FIX(10), FIX(37), 256): t = 1.0 -> b = 9472 (a u8 t gave a = 2560) */
u16 r_lerp_t300;     /* fixLerp(FIX(10), FIX(37), 300): clamped to b  -> 9472 */
u16 r_oam_id256;     /* oamSetX(256, ..) then oamSetY(257, ..): refused, sprites 0/1 keep 0x21 / 0x43
                      * (u8 ids wrapped to 0 and 1 and overwrote them) -> 0x4321 */
u16 r_meta_n;        /* oamDrawMetasprite(10, ..., OBJ_FLIPX), two items: next free id -> 12 */
u16 r_meta_style;    /* oamDrawMetasprite(20, ..., 0): next free id -> 22, pieces at x 100 / 108 -> 0x6C64 in r_meta_plain */
u16 r_meta_plain;
u16 r_meta_flipx;    /* ... OBJ_FLIPX in a 16-wide box of 8-pixel pieces: x 108 / 100 -> 0x646C */
u16 r_meta_flipattr; /* ... and each piece's own H-flip bit toggled -> 0x40 */
u16 r_meta_piece32;  /* a 32-pixel piece in a 64-wide box, flipped: x 10 + 32 -> 42 (the 11-argument form assumed 16: 58) */
u16 r_meta_edge;     /* the draw in assembly (2026-10-12): pieces at x -63 and y 239 drawn, x -64 and y 240 skipped: 2 ids of 4 -> 2 */
u16 r_meta_attr;     /* a piece naming no palette under basePalette 5, priority 2, tile 0xF0 + base 0x10 = 0x100:
                      * attribute (2 << 4) | (5 << 1) | bit 8 of the tile = 0x2B, tile low byte 0 -> 0x2B00 */
u16 r_meta_xhi;      /* the same piece at x -10 + 8 = -2: x low byte 0xFE, and in the high table its x bit and its
                      * size bit (OBJ_LARGE) both set -> 0x03FE */
u16 r_meta_flipy;    /* OBJ_FLIPY in a 24-tall box of 8-pixel pieces: the piece at dy 0 lands at y 50 + 16 = 66, its
                      * V bit set -> 0x8042 */
u16 r_meta_full;     /* three pieces from id 126: two drawn, the table is full at 128 -> 128, and oam_max_id 127 -> 0x7F80 */
extern u8 oam_max_id;
static const MetaspriteItem lotd_edge[] = {
    METASPR_ITEM(-63, 0, 0, 0), METASPR_ITEM(-64, 0, 0, 0),
    METASPR_ITEM(0, 239, 0, 0), METASPR_ITEM(0, 240, 0, 0),
    METASPR_TERM,
};
static const MetaspriteItem lotd_attr[] = { METASPR_ITEM(8, 0, 0xF0, OBJ_PRIO(2)), METASPR_TERM };
static const MetaspriteItem lotd_three[] = {
    METASPR_ITEM(0, 0, 0, 0), METASPR_ITEM(8, 0, 1, 0), METASPR_ITEM(16, 0, 2, 0), METASPR_TERM,
};
static const MetaspriteStyle lotd_style5 = {
    .baseTile = 0x10, .basePalette = 5, .size = OBJ_LARGE, .pieceSize = 8, .width = 16, .height = 24,
};
static const MetaspriteItem lotc_meta[] = {
    METASPR_ITEM(0, 0, 0, 0),
    METASPR_ITEM(8, 0, 1, 0),
    METASPR_TERM,
};

static const MetaspriteStyle lotc_style = {
    .baseTile = 0, .basePalette = 0, .size = OBJ_SMALL,
    .pieceSize = 8, .width = 16, .height = 8,
};
static const MetaspriteStyle lotc_style32 = {
    .baseTile = 0, .basePalette = 0, .size = OBJ_LARGE,
    .pieceSize = 32, .width = 64, .height = 32,
};

static u16 nmi_burn;
static void nmiBurn(void) {
    u16 i;
    for (i = 0; i < 40; i++) {
        nmi_burn += i;
    }
}

static void coverage_lot_c(void) {
    AudioVoiceState vs;
    AudioSample smp;
    u8 i;

    r_aud_badvoice = audioSetVoiceVolume(9, 60, 30);
    r_aud_badstop  = audioStopVoice(8);
    r_aud_vset_bad = audioSetVoiceVolumePitch(8, 1, 1);
    r_aud_setvol   = audioSetVolume(100);  /* 100: audio_v2.toml pins MVOL to it */
    r_aud_noplay   = audioPlaySample(63);
    audioGetVoiceState(0, &vs);
    r_aud_v0_live = vs.active;
    r_aud_on     = audioPlaySampleOn(6, 0, 100, AUDIO_PAN_CENTER, 0x1A2B);
    r_aud_on_bad = audioPlaySampleOn(8, 0, 100, AUDIO_PAN_CENTER, 0x1000);
    r_aud_on_rr  = audioPlaySampleEx(0, 100, AUDIO_PAN_CENTER, 0x1000);   /* round-robin: voice 1 */
    audioStopVoice(0);
    for (i = 0; i < 6; i++) WaitForVBlank();
    audioGetVoiceState(0, &vs);
    r_aud_v0_stop = vs.active;
    audioGetVoiceState(1, &vs);
    r_aud_v1_live = vs.active;
    audioStopAll();
    for (i = 0; i < 6; i++) WaitForVBlank();
    audioGetVoiceState(1, &vs);
    r_aud_all_stop = vs.active;
    audioUnloadSample(0);
    r_aud_unload = audioGetSampleInfo(0, &smp);
    r_aud_unfree = audioGetFreeMemory();

    /* 400 loads, each ending at another phase of the frame, under a
     * vblank callback of a few thousand master cycles (a game's handler:
     * an empty one returns before the window closes). */
    r_audio_phase = 0;
    nmiSet(nmiBurn);
    {
        u16 ph;
        for (ph = 0; ph < 400; ph++) {
            if (audioLoadSample(1, pat_brr, 9, 0) != AUDIO_OK) r_audio_phase++;
            audioUnloadSample(1);
        }
    }
    nmiClear();

    /* sprites: a two-item metasprite mirrored in a 16-px-wide box lands its
     * items swapped (dx = 16 - dx - 8) with the flip bit set; asserted on
     * luna's OAM view. oamDynamicSetSize writes the per-sprite size table. */
    {
        u16 wide = 256;                     /* a variable: a literal 256 into a u8
                                             * parameter is a compile error, the
                                             * truncation of a variable is silent */
        r_lerp_t256 = (u16)fixLerp(FIX(10), FIX(37), wide);
        r_lerp_t300 = (u16)fixLerp(FIX(10), FIX(37), wide + 44);
        r_lerp_wide = (u16)fixLerp(FIX(-64), FIX(64), (u16)(wide >> 1));   /* t = 128 */
        oamSetX(0, 0x21);
        oamSetY(1, 0x43);                   /* stored as given */
        oamSetX(wide, 0x99);
        oamSetY(wide + 1, 0x77);
        r_oam_id256 = (u16)oamMemory[0] | ((u16)oamMemory[5] << 8);
        oamHide(5);
        WaitForVBlank();
        r_hide_x = oamMemory[20];
    }
    {
        static const MetaspriteStyle lotc_style = { 0, 0, OBJ_SMALL, 8, 16, 8 };   /* 8-pixel pieces, a 16x8 metasprite: the mirror is 8 */
        r_meta_n = oamDrawMetasprite(10, 100, 50, lotc_meta, &lotc_style, OBJ_FLIPX);
    }
    r_meta_style = oamDrawMetasprite(20, 100, 50, lotc_meta, &lotc_style, 0);
    r_meta_plain = (u16)oamMemory[80] | ((u16)oamMemory[84] << 8);
    oamDrawMetasprite(20, 100, 50, lotc_meta, &lotc_style, OBJ_FLIPX);
    r_meta_flipx = (u16)oamMemory[80] | ((u16)oamMemory[84] << 8);
    r_meta_flipattr = oamMemory[83] & 0xC0;
    oamDrawMetasprite(24, 10, 50, lotc_meta, &lotc_style32, OBJ_FLIPX);
    r_meta_piece32 = oamMemory[96];
    r_meta_edge = oamDrawMetasprite(30, 0, 0, lotd_edge, &lotc_style, 0) - 30;
    oamDrawMetasprite(32, -10, 50, lotd_attr, &lotd_style5, 0);
    r_meta_attr = (u16)oamMemory[130] | ((u16)oamMemory[131] << 8);
    r_meta_xhi = (u16)oamMemory[128] | ((u16)(oamMemory[520] & 0x03) << 8);
    oamDrawMetasprite(34, 100, 50, lotd_attr, &lotd_style5, OBJ_FLIPY);
    r_meta_flipy = (u16)oamMemory[137] | ((u16)(oamMemory[139] & 0x80) << 8);
    r_meta_full = oamDrawMetasprite(126, 0, 0, lotd_three, &lotc_style, 0) | ((u16)oam_max_id << 8);
    oamHide(126);                         /* the lot-F reads expect sprites 124-127 as oamInit left them */
    oamHide(127);
    oamDynamicSetSize(0, 16);
    WaitForVBlank();
    /* bank-byte chantier: an OAM table in ROM. Right after WaitForVBlank we
     * are inside VBlank, and nothing re-arms the NMI's own OAM upload after
     * this, so luna's final OAM view holds these two sprites. */
    dmaCopyOam(oam_rom, 8);
}

/* Lot B runs in its own function: main()'s frame already puts the stack
 * ~920 bytes deep during the audio driver's boot, and growing it with more
 * temporaries pushed the stack into the result globals (found by
 * --trace-writes on r_region: NmiHandler and cmd_send were the writers). */
static void coverage_lot_b(void) {
    u8 i;

    r_fix_abs_n    = (u16)fixAbs(FIX(-3));
    r_fix_abs_p    = (u16)fixAbs(FIX(2));
    r_fix_clamp_lo = (u16)fixClamp(FIX(-9), FIX(-1), FIX(1));
    r_fix_clamp_hi = (u16)fixClamp(FIX(9), FIX(-1), FIX(1));
    r_fix_clamp_in = (u16)fixClamp(fx_half, FIX(-1), FIX(1));
    r_fix_sqrt     = (u16)fixSqrt(FIX(16));
    r_atan_e   = atan2_8(0, 10);
    r_atan_s   = atan2_8(10, 0);
    r_atan_w   = atan2_8(0, -10);
    r_atan_n   = atan2_8(-10, 0);
    r_atan_se  = atan2_8(10, 10);
    r_atan_lut = atan2_8(5, 10);

    bgSetScrollX(1, 300);
    bgSetScrollY(1, 77);
    r_bg_sx = bgGetScrollX(1);
    r_bg_sy = bgGetScrollY(1);
    bgSetScrollX(2, 5);
    bgInit(2);
    r_bg_init = bgGetScrollX(2);
    /* bgInitTileSetData: 32 bytes to VRAM word 0x6000 (byte 0xC000, unused
     * by this fixture), gfx pointer left alone (0xFF); test_libtest.py
     * dumps VRAM and compares. The two DMA bank variants land next to it
     * and in CGRAM 250-251; dmaTransfer, the raw one, in CGRAM 254-255. */
    bgInitTileSetData(0xFF, lotb_vram, 16, 0x6000);
    dmaFillVRAM(0x1234, 0x6100, 8);         /* a WORD fill: 34 12 34 12 ... (was 34 34) */
    dmaCopyVram(lotb_vram + 16, 0x6008, 16);
    /* the queue: a row of 8 bytes, an entry of 0 bytes (skipped: 0 would be
     * 65,536 to the DMA), a column of two words — 32 words apart */
    vramQueuePush(lotb_vram, 0x6200, 8, VRAM_QUEUE_ROW);
    vramQueuePush(lotb_vram, 0x6300, 0, VRAM_QUEUE_ROW);
    vramQueuePush(lotb_vram + 8, 0x6240, 4, VRAM_QUEUE_COLUMN);
    r_vq[0] = vram_queue_count;             /* 3 */
    r_vqc[0] = vramQueueCost();             /* 8 + 0 + 4 + 3 * 80 = 252 */
    vramQueueFlush();
    r_vq[1] = vram_queue_count;             /* 0 */
    r_vqc[1] = vramQueueCost();             /* 0 */
    r_vq[2] = vramQueueFree();              /* 40: VRAM_QUEUE_MAX of this fixture's Makefile */
    vramQueueFlush();                       /* empty: returns at once */
    r_vq[3] = 0x0A51;
    /* a 16x16 frame: strips at sheet + 0 and + 512, to VRAM words $6400 and
     * $6500, 64 bytes each */
    vq_sheet[0] = 0xA1; vq_sheet[63] = 0xA2; vq_sheet[512] = 0xB1; vq_sheet[575] = 0xB2;
    r_vqs[0] = vramQueuePushSprite(vq_sheet, 0x6400, 16);      /* 1 */
    r_vqs[1] = vram_queue_count;                               /* 2 */
    r_vqc[2] = vramQueueCost();                                /* 2 * (64 + 80) = 288 */
    r_vqs[2] = vram_queue_src[1] - vram_queue_src[0];          /* 512 */
    r_vqs[3] = vram_queue_addr[1];                             /* $6500 */
    r_vqs[4] = vram_queue_size[0] | (vram_queue_step[1] << 8); /* 64, $80 */
    vramQueueFlush();
    vram_queue_refused = 0;                                    /* count from here */
    r_vqs[5] = vramQueuePushSprite(vq_sheet, 0x6400, 4);       /* under 8 pixels: 0 */
    vram_queue_count = VRAM_QUEUE_MAX - 2;
    r_vqs[6] = vramQueuePushSprite(vq_sheet, 0x6400, 32);      /* four strips, two places left: 0 */
    r_vqs[7] = vram_queue_count;                               /* still 38: nothing noted */
    vram_queue_count = 0;
    r_vqref[0] = vram_queue_refused;                           /* 2: too small, no room */
    /* the capacity the library reads (vram_queue_max, the project's) is the
     * one C was given: pushes until one is refused */
    r_vqcap = 0;
    while (vramQueuePush(lotb_vram, 0x6200, 8, VRAM_QUEUE_ROW) && r_vqcap < 300)
        r_vqcap++;                                             /* 40 */
    r_vqref[1] = vram_queue_refused;                           /* 3: the one past the capacity */
    vram_queue_count = 0;
    vram_queue_cost = 0;
    /* the cost stops at $FFFF: past it by the sum, by size + 96 alone, and
     * by a sprite's strips; a count emptied by hand, then a flush, clears it */
    vram_queue_cost = 0xFF00;
    vramQueuePush(lotb_vram, 0x6300, 0x100, VRAM_QUEUE_ROW);
    r_vqc[3] = vramQueueCost();                                /* $FFFF */
    vram_queue_count = 0;
    vramQueueFlush();
    r_vqc[4] = vramQueueCost();                                /* 0 */
    vramQueuePush(lotb_vram, 0x6300, 0xFFC0, VRAM_QUEUE_ROW);
    r_vqc[5] = vramQueueCost();                                /* $FFFF */
    vram_queue_cost = 0xFFF0;
    vramQueuePushSprite(vq_sheet, 0x6400, 16);
    r_vqc[6] = vramQueueCost();                                /* $FFFF */
    vram_queue_count = 0;
    vramQueueFlush();
    r_vqc[7] = vramQueueCost();                                /* 0 */
    /* vramQueuePushWithin: a budget of 252 takes a 172-byte entry exactly (172 + 80), refuses
     * the next, a full queue refuses whatever the budget, and the sum cannot wrap; no refusal is
     * counted, and a refused push changes nothing */
    vram_queue_count = 0;
    vram_queue_cost = 0;
    vram_queue_refused = 0;
    r_vqw[0] = vramQueuePushWithin(lotb_vram, 0x6700, 172, VRAM_QUEUE_ROW, 252) | (vram_queue_count << 8);   /* 1, count 1 */
    r_vqw[1] = vramQueueCost() | (vram_queue_addr[0] == 0x6700 ? 0 : 0x8000);                                /* 252 */
    r_vqw[2] = vramQueuePushWithin(lotb_vram, 0x6710, 2, VRAM_QUEUE_ROW, 252) | (vram_queue_count << 8);     /* 0, count 1 */
    r_vqw[3] = vram_queue_refused | (vramQueueCost() == 252 ? 0 : 0x8000);                                    /* 0 */
    vram_queue_count = VRAM_QUEUE_MAX;
    r_vqw[4] = vramQueuePushWithin(lotb_vram, 0x6710, 2, VRAM_QUEUE_ROW, 0xFFFF) | (vram_queue_count << 8); /* 0, 40 */
    vram_queue_count = 0;
    vram_queue_cost = 0xFFF0;
    r_vqw[5] = vramQueuePushWithin(lotb_vram, 0x6710, 0x20, VRAM_QUEUE_ROW, 0xFFFF) | (vram_queue_cost << 4); /* 0, cost kept */
    vram_queue_count = 0;
    vram_queue_cost = 0;
    /* vramQueuePushSpriteWithin: a 16x16 frame costs 2 * (64 + 80) = 288 and takes a budget of
     * 288 exactly, refuses one byte short of a second, refuses when its two strips do not both
     * fit (whatever the budget), refuses a sum past $FFFF, takes a 32x32 frame (4 * (128 + 80) =
     * 832) at 832, and refuses under 8 pixels; a refusal notes nothing and counts nothing */
    vram_queue_refused = 0;
    r_vqsw[0] = vramQueuePushSpriteWithin(vq_sheet, 0x6400, 16, 288) | (vram_queue_count << 8);           /* 1, count 2 */
    r_vqsw[1] = vramQueueCost()
              | ((vram_queue_src[1] - vram_queue_src[0] == 512 && vram_queue_addr[1] == 0x6500
                  && vram_queue_size[0] == 64 && vram_queue_step[1] == VRAM_QUEUE_ROW
                  && vram_queue_cum[0] == 144) ? 0 : 0x8000);                                          /* 288 */
    r_vqsw[2] = vramQueuePushSpriteWithin(vq_sheet, 0x6400, 16, 288 + 287) | (vram_queue_count << 8);     /* 0, count 2 */
    r_vqsw[3] = vram_queue_refused | (vramQueueCost() == 288 ? 0 : 0x8000);                              /* 0 */
    vram_queue_count = VRAM_QUEUE_MAX - 1;
    vram_queue_cost = 0;
    r_vqsw[4] = vramQueuePushSpriteWithin(vq_sheet, 0x6400, 16, 0xFFFF) | (vram_queue_count << 8);       /* 0, count 39 */
    r_vqsw[5] = vram_queue_refused | (vramQueueCost() == 0 ? 0 : 0x8000);                                /* 0 */
    vram_queue_count = 0;
    vram_queue_cost = 0xFF00;
    r_vqsw[6] = vramQueuePushSpriteWithin(vq_sheet, 0x6400, 32, 0xFFFF) | (vram_queue_count << 8)
              | (vram_queue_cost == 0xFF00 ? 0 : 0x8000);                                              /* 0, cost kept */
    vram_queue_cost = 0;
    r_vqsw[7] = vramQueuePushSpriteWithin(vq_sheet, 0x6400, 32, 832) | (vram_queue_count << 8)
              | (vram_queue_cost == 832 ? 0 : 0x8000);                                                 /* 1, count 4 */
    vram_queue_count = 0;
    vram_queue_cost = 0;
    r_vqsw[8] = vramQueuePushSpriteWithin(vq_sheet, 0x6400, 4, 0xFFFF) | (vram_queue_count << 8)
              | (vram_queue_refused << 12);                                                            /* 0 */
    vram_queue_count = 0;
    vram_queue_cost = 0;
    /* vramQueueFlushUntil. The second entry is made dear by hand (its
     * running cost past any VBlank), so the cut does not depend on the
     * line the call lands on: the first entry goes, the second and third
     * stay at the head in order, and the third, to the first one's
     * address, reaches VRAM last. */
    vramQueuePush(lotb_vram, 0x6600, 8, VRAM_QUEUE_ROW);       /* running cost 88 */
    vram_queue_cost = 0x8000;
    vramQueuePush(lotb_vram + 8, 0x6610, 8, VRAM_QUEUE_ROW);   /* $8058 */
    vramQueuePush(lotb_vram + 16, 0x6600, 8, VRAM_QUEUE_ROW);  /* $80B0 */
    r_vqu[0] = vramQueueFlushUntil(0);       /* line 0 is past: nothing sent, 3 left */
    WaitForVBlank();
    r_vqu[1] = vramQueueFlushUntil(262);     /* the first sent: 2 left */
    r_vqu[2] = vram_queue_addr[0];           /* $6610 */
    r_vqu[3] = vram_queue_addr[1];           /* $6600 */
    r_vqu[4] = vram_queue_cum[0];            /* $8058 - 88 = $8000 */
    r_vqu[5] = vramQueueCost();              /* $80B0 - 88 = $8058 */
    vram_queue_cost = 176;
    vram_queue_cum[0] = 88;
    vram_queue_cum[1] = 176;
    WaitForVBlank();
    r_vqu[6] = vramQueueFlushUntil(262);     /* both sent: 0 left */
    r_vqu[7] = vramQueueCost();              /* 0 */
    dmaCopyCGram(lotb_pal, 250, 4);
    WaitForVBlank();
    REG_CGADD = 254;
    dmaTransfer(1, 0x00, lotb_pal2, 0x22, 4);   /* far pointer: the bank travels with it */
    {
        u16 i, n;
        for (i = 0; i < 320; i++) dmat_dst[i] = 0xEE;
        *(vu16 *)0x2181 = (u16)dmat_dst;            /* WMADD: dmat_dst, bank $7E */
        *(vu8 *)0x2183 = 0x00;
        dmaTransfer(7, 0x00, dmat_src, 0x80, 300);  /* ROM -> $2180, size > 255 */
        dmaTransfer(3, 0x08, dmat_src + 5, 0x80, 4);/* fixed source: 4 x byte 5 */
        dmaTransfer(8, 0x00, dmat_src, 0x80, 16);   /* refused: nothing written */
        for (n = 0, i = 0; i < 300; i++) n += (dmat_dst[i] != dmat_src[i]);
        r_dmat[0] = n;                                         /* 0 */
        r_dmat[1] = dmat_dst[255] | (dmat_dst[256] << 8);      /* $43FC */
        r_dmat[2] = dmat_dst[299] | (dmat_dst[300] << 8);      /* $2670 */
        r_dmat[3] = dmat_dst[303] | (dmat_dst[304] << 8);      /* $EE26 */
        for (n = 0, i = 304; i < 320; i++) n += (dmat_dst[i] == 0xEE);
        r_dmat[4] = n;                                         /* 16 */
        r_dmat[5] = (u16)((u32)dmat_src >> 16) != 0;           /* 1: not bank $00 */
        r_dmat[6] = REG_DMAP(3) | (REG_BBAD(7) << 8);          /* $8008 */
        r_dmat[7] = *(vu16 *)0x4372 - (u16)dmat_src;           /* 300: A1T7 advanced */
    }
    oamSetTile(3, 0x1AB);                   /* OAM byte 14 = 0xAB, byte 15 bit 0 = 1 */
    WaitForVBlank();
    dmaCopyOam(oamMemory, 544);             /* what the NMI does, done by hand */

    textPutChar('\n');
    textPrint("AB");
    r_text_x = textGetX();
    textFlush();
    r_text_flush = tilemap_update_flag;
    resetFrameCount();
    r_frame_reset = frame_count;
    mapSetMapOptions(MAP_OPT_1WAY | MAP_OPT_BG2);   /* mapoptions ($7E) asserted by symbol */
    r_mouse = mouseIsConnected(0) | (u16)mouseGetX(0) | (u16)mouseGetY(0)
            | mouseButtonsHeld(0) | mouseButtonsPressed(0);
    mouseSetSensitivity(0, MOUSE_SENS_HIGH);
    r_mouse_sens = mouseGetSensitivity(0);
    /* N2: which name reads which crt0 word. No scope is plugged, so the NMI
     * leaves these words alone and the fixture can plant them. */
    scope_down = 0x0011; scope_held = 0x0022;
    r_scope_names = (scopeButtonsHeld() == 0x0011 && scopeButtonsRepeat() == 0x0022) ? 1 : 0;
    scope_down = 0; scope_held = 0;
    r_scope = scopeButtonsHeld() | scopeButtonsRepeat() | scopeButtonsPressed()
            | scopeGetX() | scopeGetY() | scopeGetRawX() | scopeGetRawY();
    scopeSetRepeatDelay(7);
    r_scope_delay = scope_repdelay;
    (void)scopeSinceShot();

    /* object engine: gravity, refresh, object-object collision */
    objInitEngine();
    objInitFunctions(0, 0, 0, objRefreshProbe);
    objInitGravity(0x0040, 0);
    obj_peeker = objNew(0, 16, 16);        /* in the air over the loaded map */
    objGetPointer(obj_peeker);
    objWorkspace.width = 8; objWorkspace.height = 8; objWorkspace.yvel = 0;
    objCollidMap(obj_peeker & 0xFF);
    r_obj_grav = (u16)objWorkspace.yvel;
    r_obj_air  = objWorkspace.tilestand;
    obj_ground = objNew(0, 64, 216);       /* deep in the solid ground band */
    objGetPointer(obj_ground);
    objWorkspace.width = 8; objWorkspace.height = 8; objWorkspace.yvel = 0;
    objCollidMap(obj_ground & 0xFF);
    r_obj_stand = objWorkspace.tilestand;
    objKill(obj_ground);                    /* leave the pool as the later vectors expect */
    obj_other = objNew(0, 20, 20);          /* overlaps the first one */
    objGetPointer(obj_other);
    objWorkspace.width = 8; objWorkspace.height = 8;
    objUpdateAll();                         /* computes onscreen for both */
    obj_refresh_calls = 0;
    objRefreshAll();
    r_obj_refresh = obj_refresh_calls;
    r_obj_cobj = objCollidObj(obj_peeker & 0xFF, obj_other & 0xFF);
    objGetPointer(obj_other);
    objWorkspace.xpos[1] = 60;              /* 40 px to the right: apart */
    objUpdateAll();
    r_obj_cobj_no = objCollidObj(obj_peeker & 0xFF, obj_other & 0xFF);
    r_obj_cobj_h = objCollidObj(obj_peeker, obj_other) | ((obj_peeker >> 8) ? 0x100 : 0);

    /* profile: the frame counter it reads is crt0's; a scanline is < 262 */
    profileInit();
    r_prof_scan   = (profileGetScanline() < 262) ? 1 : 0;
    r_prof_lag    = profileGetLagFrames();
    profileColorStart(2);
    profileScanlineStart();
    for (i = 0; i < 200; i++) { r_prof_lines = (u16)(r_prof_lines + i); if (i == 255) break; }
    r_prof_lines = profileScanlineEnd();
    profileColorEnd();

    /* PPU-side, asserted in test_libtest.py: mosaic, SETINI, colour math.
     * profileInit wrote CGADSUB/COLDATA above; colour math last. (Mode 7 is
     * not linked here: its sine table is 256 bytes of bank-$00 RAM this
     * fixture does not have — see the second fixture, lot C.) */
    mosaicSetSize(20);
    r_mosaic = mosaicGetSize();
    /* N3: the "SetLayers" pair REPLACES the set — the deprecated name is the
     * first call so it stays executed while it ships. MOSAIC ends 0xF1. */
    mosaicSetLayers(LAYER_BG2);
    mosaicSetLayers(LAYER_BG1);
    colorMathSetLayers(LAYER_BG2);
    colorMathSetLayers(LAYER_BG1);
    r_cm_layers = colormath_cgadsub & 0x3F;
    videoSetObjInterlace(1);
    videoSetOverscan(1);
    videoSetPseudoHires(1);
    videoSetPseudoHires(0);
    colorMathTransparency50(LAYER_BG1);
    colorMathSetCondition(COLORMATH_INSIDE);
    colorMathSetBrightness(10);
    colorMathSetChannel(COLDATA_BLUE, 20);

}

/* main() used to hold everything below in ONE frame: 734 bytes, which with
 * the audio boot, the NMI and cmd_send on top reached down into the result
 * globals (second time: s_map_width / s_cursor_y, 2026-09-21; the first is
 * told above coverage_lot_b). Each part has its own frame now, released
 * before the next one runs; the order of execution is unchanged. */
static void part_math_anim(void) {
    u8 i;
    AnimPlayer ap = ANIM_PLAYER_INIT;
    RmwProbe rmw;

    r_fmul_a    = (u16)fixMul(FIX(2), fx_half);
    r_fmul_neg  = (u16)fixMul(FIX(-3), FIX(2));
    r_fmul_frac = (u16)fixMul(fx_15, fx_15);
    r_fmul_nn   = (u16)fixMul(FIX(-1), FIX(-1));
    r_fdiv_a    = (u16)fixDiv(FIX(100), FIX(5));
    r_fdiv_frac = (u16)fixDiv(FIX(1), FIX(4));
    r_fdiv_neg  = (u16)fixDiv(FIX(-6), FIX(2));
    r_fdiv_zero = (u16)fixDiv(FIX(7), 0);
    r_lerp_mid  = (u16)fixLerp(FIX(0), FIX(100), 128);
    r_lerp_t0   = (u16)fixLerp(FIX(10), FIX(20), 0);
    r_lerp_down = (u16)fixLerp(FIX(20), FIX(10), 128);
    r_lerp_t255 = (u16)fixLerp(FIX(0), FIX(100), 255);
    r_f32mul    = (u32)fix32Mul(FIX32(3), FIX32(2));
    r_f32mul_n  = (u32)fix32Mul(FIX32(-3), FIX32(2));
    r_f32mul_f  = (u32)fix32Mul(f32_15, f32_15);
    r_f32div    = (u32)fix32Div(FIX32(6), FIX32(2));
    r_f32div_n  = (u32)fix32Div(FIX32(-6), FIX32(2));
    r_f32div_f  = (u32)fix32Div(FIX32(1), FIX32(4));
    r_f32div_r  = (u32)fix32Div(FIX32(1), FIX32(3));
    r_div_a    = div16(100, 7);
    r_mod_a    = mod16(100, 7);
    r_div_max  = div16(65535, 1);
    r_div_zero = div16(42, 0);
    r_mod_zero = mod16(42, 0);
    r_mul      = mul16(123, 45);
    mu_a = 65535UL;  mu_b = 65535UL;  r_mul32[0] = mu_a * mu_b;   /* 0xFFFE0001 */
    mu_a = 0UL;      mu_b = 1234UL;   r_mul32[1] = mu_a * mu_b;   /* 0 */
    mu_a = 256UL;    mu_b = 256UL;    r_mul32[2] = mu_a * mu_b;   /* 0x00010000 */
    mu_a = 40000UL;  mu_b = 3UL;      r_mul32[3] = mu_a * mu_b;   /* 0x0001D4C0 */
    mu_a = 65536UL;  mu_b = 1UL;      r_mul32[4] = mu_a * mu_b;   /* a_hi set */
    mu_a = 1UL;      mu_b = 65536UL;  r_mul32[5] = mu_a * mu_b;   /* b_hi set */
    mu_a = 70000UL;  mu_b = 70000UL;  r_mul32[6] = mu_a * mu_b;   /* both high words set, low 32 bits */
    mu_a = 123456UL; mu_b = 3UL;      r_mul32[7] = mu_a * mu_b;   /* a_hi set, b_hi zero */
    {
        u16 n = 0, k;
        fadeStart(FADE_OUT, 2);
        r_fade[0] = fadeRunning();
        r_fade[1] = getBrightness();
        while (fadeStep()) {
            n++;
        }
        r_fade[2] = n;
        r_fade[3] = fadeRunning();
        r_fade[4] = getBrightness();
        fadeStart(FADE_IN, 0);
        r_fade[5] = getBrightness();
        r_fade[6] = fadeStep();
        fadeStart(FADE_IN, 1);
        for (k = 0; k < 5; k++) {
            fadeStep();
        }
        r_fade[7] = getBrightness();
        setBrightness(15);
    }
    r_sqrt     = sqrt16(144);
    r_sdiv_cast = (u16)((s16)-30000 / (s16)(sdiv_op | 1));

    rmw.tab = rmw_tab; rmw.idx = 0; rmw.cnt = 2; rmw.fl = 0; rmw.rsv = 0;
    rmw_step(&rmw);
    rmw_step(&rmw);
    r_rmw_u8 = rmw_step(&rmw);

    /* anim: stopped player returns ANIM_NONE */
    r_anim_stop = animTick(&ap);

    /* LOOP wrap: {10,20,30} speed 2 -> tick sequence
     * 10,10,20,20,30,30,10 — 7 ticks end back on frame 0 (value 10) */
    animPlay(&ap, &clip_a);
    for (i = 0; i < 7; i++) r_anim_loop = animTick(&ap);

    /* continue-if-same: 3 more ticks land on frame 1 (20); re-play of the
     * same clip must NOT reset; the next tick stays on 20 */
    animRestart(&ap);                /* deterministic base */
    animTick(&ap);                   /* 10 (frame 0, tick 1/2) */
    animTick(&ap);                   /* 10 (frame 0, tick 2/2 -> advance) */
    animPlay(&ap, &clip_a);          /* same clip, running: must NOT reset */
    r_anim_cont = animTick(&ap);     /* frame 1 -> 20 */

    /* switch: a different clip resets immediately to its frame 0 */
    animPlay(&ap, &clip_b);
    r_anim_switch = animTick(&ap);   /* 77 */

    /* ONCE: {5,6} speed 1 -> 5 ticks: 5,6 then holds 6 */
    animPlay(&ap, &clip_once);
    for (i = 0; i < 5; i++) r_anim_once = animTick(&ap);
    r_anim_done = animDone(&ap) ? 1 : 0;

    mr_load_low();   /* map tables and map in WRAM (above): (P) then (L) */

    /* map getters from C (issue #103): load the real map, consult it */
    mapLoad(mapdata, tilesetdef, tilesetatt);
    r_map_tile  = mapGetMetaTile(1280, 200);
    r_map_prop  = mapGetMetaTilesProp(1280, 200);
    r_map_prop0 = mapGetMetaTilesProp(0, 0);

    textModeInit();

    /* 40 rows of >= 7 glyphs each: rows 32-39 must wrap to rows 0-7.
     * Pre-fix they wrote at buffer offsets 2048+, i.e. over text_config
     * (glyph 6 of row 32 lands exactly on map_width). */
    for (i = 0; i < 40; i++) {
        textPrint("OVERFLOW");
        textPutChar('\n');
    }

    s_map_width = text_config.map_width;
    s_cursor_y  = textGetY();

    /* NMI-context math (#113): compute once inside the callback, then
     * wait until it ran before declaring the fixture done. */
    nmiSet(nmiMathProbe);
    while (!nmi_math_done) {
        WaitForVBlank();
    }
    nmiClear();
}

static void part_collision_sram(void) {
    /* --- L2c: collision --- */
    {
        Rect a, b, c, in, r;
        s16 ox, oy;
        u8 k;
        rectInit(&a, 10, 10, 16, 16);
        rectInit(&b, 20, 20, 16, 16);
        rectInit(&c, 30, 10, 8, 8);
        rectInit(&in, 12, 12, 4, 4);
        r_col_rect    = collideRect(&a, &b);
        r_col_rect_no = collideRect(&a, &c);
        r_col_pt_in   = collidePoint(15, 15, &a);
        r_col_pt_edge = collidePoint(26, 15, &a);
        ox = oy = 99;
        r_col_ex    = collideRectEx(&a, &b, &ox, &oy);
        r_col_ex_ox = (u16)ox;
        r_col_ex_oy = (u16)oy;
        r_col_ex_no    = collideRectEx(&a, &c, &ox, &oy);
        r_col_ex_no_ox = (u16)ox | (u16)oy;
        r_col_tile     = collideTile(8, 8, col_map, 4);
        r_col_tile0    = collideTile(0, 0, col_map, 4);
        r_col_tile_neg = collideTile(-1, 5, col_map, 4);
        r_col_tile_far = collideTile(40, 0, col_map, 4);
        r_col_tile16   = collideTileEx(16, 16, col_map, 4, 16);
        r_col_tile8x   = collideTileEx(24, 16, col_map, 4, 8);
        rectInit(&r, 0, 0, 8, 8);
        r_col_rtile0 = collideRectTile(&r, col_map, 4);
        rectSetPos(&r, 4, 4);
        r_col_rtile1 = collideRectTile(&r, col_map, 4);
        rectInit(&r, 5, 6, 7, 8);
        r_rect_x = (u16)r.x; r_rect_y = (u16)r.y; r_rect_w = r.width; r_rect_h = r.height;
        rectSetPos(&r, -3, 9);
        r_rect_px = (u16)r.x; r_rect_py = (u16)r.y;
        rectGetCenter(&a, &ox, &oy);
        r_rect_cx = (u16)ox; r_rect_cy = (u16)oy;
        r_rect_in  = rectContains(&in, &a);
        r_rect_out = rectContains(&a, &in);

        /* --- L2c: sram --- */
        for (k = 0; k < 16; k++) { save_buf[k] = (u8)(k * 3 + 1); load_buf[k] = 0xAA; }
        sramSave(save_buf, 16);
        sramLoad(load_buf, 16);
        r_sram_rt = 0;
        for (k = 0; k < 16; k++) if (load_buf[k] == save_buf[k]) r_sram_rt++;
        sramSaveOffset(save_buf, 8, 0x100);
        sramLoadOffset(load_buf2, 8, 0x100);
        r_sram_off  = load_buf2[7];
        r_sram_off0 = load_buf2[0];
        sramSaveOffset((const u8 *)0xFFC0, 4, 0x300);   /* ROM bank $00: the header's title */
        sramLoadOffset(load_buf2, 4, 0x300);
        r_sram_rom0 = load_buf2[0];
        r_sram_ck  = sramChecksum(save_buf, 16);
        r_sram_ck0 = sramChecksum(save_buf, 0);
        sramClear(16);
        sramLoad(load_buf, 16);
        r_sram_clear = 0;
        for (k = 0; k < 16; k++) r_sram_clear |= load_buf[k];
    }
}

static void part_objects_irq(void) {
    u8 i;

    /* --- object engine: owner-tracked workspace + null-callback guard ---
     * Runs after mapLoad() above, so the camera globals the update pass
     * culls against are initialised. */
    objInitEngine();
    objInitFunctions(0, 0, objPeekUpdate, 0);   /* typed: no casts */
    /* type 1 is deliberately never registered */
    obj_peeker = objNew(0, 16, 16);
    objGetPointer(obj_peeker);
    objWorkspace.width = 8; objWorkspace.height = 8;
    obj_other = objNew(1, 32, 16);
    objGetPointer(obj_other);
    objWorkspace.yvel = 0x0BAD;
    objGetPointer(obj_peeker);         /* reloading flushes the edit above */
    objUpdateAll();
    r_obj_alive = 0xA11E;
    r_obj_calls = obj_calls;
    objGetPointer(obj_peeker);
    r_obj_type = objWorkspace.type;
    r_obj_edit = (u16)objWorkspace.yvel;
    objGetPointer(obj_other);
    r_obj_other = (u16)objWorkspace.yvel;

    /* --- objCollidMap1D friction: off by default, opt-in, clamped at 0 --- */
    objGetPointer(obj_peeker);
    objWorkspace.xvel = 0x0300; objWorkspace.yvel = (s16)-0x0080;
    objCollidMap1D(obj_peeker & 0xFF);
    r_obj_fr_off = (u16)objWorkspace.xvel;          /* untouched: 0x0300 */
    objInitFriction1D(0x0100);
    objCollidMap1D(obj_peeker & 0xFF);
    r_obj_fr_x = (u16)objWorkspace.xvel;            /* 0x0200 */
    r_obj_fr_y = (u16)objWorkspace.yvel;            /* -0x80 + 0x100 clamps to 0 */

    /* --- objKillAll must give the whole pool back. Slot 0 (type 0) is
     * killed before slot 1 (type 1), so slot 1 ends up ahead of slot 0 on
     * the free list — the case the old forced head-reset leaked. --- */
    objInitEngine();
    objNew(0, 16, 16);
    objNew(1, 32, 16);
    objKillAll();
    r_obj_pool = 0;
    while (objNew(1, 16, 16) != 0) r_obj_pool++;

    /* --- An index past the 80 slots (2026-10-05): the five slot-taking
     * functions scaled it by 64 and worked on whatever lies past
     * objbuffers. Slot 106 lands on the engine's own state: its xvel field
     * is objunused (the free-list head) and its tilestand is objnextid, so
     * objCollidMap1D(106) with friction wrote 0 over the free list and the
     * next objNew handed out slot 0 again. Now the call returns at once. --- */
    objInitEngine();
    objInitFriction1D(0x0100);
    objNew(0, 16, 16);
    objCollidMap1D(106);
    objUpdateXY(106);
    objCollidMap(106);
    objCollidMapWithSlopes(106);
    r_obj_oob_cobj = objCollidObj(106, 0);
    r_obj_oob_idx = objNew(0, 48, 16) & 0xFF;
    objKillAll();

    /* --- D4: the accessors that replaced objgetid / objtokill. Type 2
     * kills itself in its update; type 0 here has no callback and stays. --- */
    {
        u16 doomed, kept;
        objInitEngine();
        objInitFunctions(2, 0, objSuicideUpdate, 0);
        objInitFunctions(0, 0, 0, 0);
        doomed = objNew(2, 16, 16);
        r_obj_curid = (objGetCurrentId() == doomed && doomed != 0) ? 1 : 0;
        r_obj_type64 = objNew(64, 0, 0);
        kept = objNew(0, 32, 16);
        objUpdateAll();
        r_obj_selfkill = objGetPointer(doomed);
        r_obj_kept = objGetPointer(kept);
        objKillAll();
    }

    /* --- the de-inlined functions and the ease rename --- */
    r_ease = (u16)easeInQuad(128) | ((u16)easeOutQuad(128) << 8);
    setBrightness(7);
    r_bright_get = getBrightness();
    setBrightness(15);
    mosaicSetSize(9);
    mosaicInit();
    r_mosaic_init = mosaicGetSize();
    scopeSetHoldDelay(30);
    r_scope_hold = scope_holddelay;

    /* --- fixed32: the asm sine against the C expression it replaced --- */
    r_f32sin_asm = (u32)fix32Sin(sin_angle);
    r_f32sin_c   = (u32)((u32)(s32)fixSin(sin_angle) << 8);

    /* --- input: the idle-pad connection test (see the comment above) --- */
    r_pad_conn  = padIsConnected(0);
    r_pad_idle  = padHeld(0);
    r_pad_conn1 = padIsConnected(1);
    r_pad_conn4 = padIsConnected(4);
    r_pad_oob   = padIsConnected(9);

    /* --- L2c: console region + vblank flag --- */
    r_region = isPAL();
    r_ispal  = isPAL();
    /* N6: rngNext/rngSeed: same seed, same first value, never 0. */
    r_rng_boot = rngNext();          /* before any reseed: the boot seed's first step */
    rngSeed(0x8001);                  /* the seed the unlatched counters gave */
    r_rng_boot_moved = (rngNext() != r_rng_boot) ? 1 : 0;
    rngSeed(0x1234); r_rng = rngNext();
    r_true_one = ((isPAL() == 0 || isPAL() == 1) && TRUE == 1) ? 1 : 0;   /* N1: one truth value */
    WaitForVBlank();
    r_invb_in = isInVBlank();
    while (isInVBlank()) { }
    r_invb_out = isInVBlank();

    /* --- L2c: IRQ path. Enable at the top of VBlank so the V-timer at
     * line 100 fires exactly once per waited frame. --- */
    irq_count = 0;
    irqSet((void *)irqTestHandler);        /* bank-0 handler: plain irqSet */
    irqSetVTimer(100);
    WaitForVBlank();
    irqEnable(IRQ_VTIMER);
    for (i = 0; i < 10; i++) WaitForVBlank();
    r_irq_a = irq_count;
    irqDisable();
    for (i = 0; i < 3; i++) WaitForVBlank();
    r_irq_b = irq_count;
    irqSet((void *)irqTestHandler);
    irqSetHTimer(64);
    WaitForVBlank();
    irqEnable(IRQ_HTIMER | IRQ_VTIMER);    /* once per frame at (64, 100) */
    for (i = 0; i < 2; i++) WaitForVBlank();
    r_irq_c = irq_count;
    irqClear();                            /* default handler: ack only */
    for (i = 0; i < 2; i++) WaitForVBlank();
    r_irq_d = irq_count;
    irqDisable();
}

/* string module (2026-10-09): the seven functions, across the three kinds of
 * memory — a const table (ROM), plain RAM and FAR RAM — with odd and even
 * counts, both directions of an overlapping move, a zero count, and bytes
 * above 0x7F in a compare. r_str[] holds 24 words; test_libtest.py has the
 * expected value of each. */
static const u8 s_rom[13] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 };
static const char s_hello[] = "HELLO";
static const char s_hi[] = "\xF0";
static const char s_lo[] = "\x10";
static FAR u8 s_far[32];
static FAR char s_buf[16];
static u8 s_near[16];
u16 r_str[24];
/* oamGetX / oamGetY (2026-10-09): what was set, read back from the shadow */
u16 r_oamget[8];
u16 r_hrange[12];   /* oamHideRange against a loop of oamHide on a patterned shadow: bytes that differ per case -> 0 x 11, then the highest id written (oam_max_id, from 0) for (120, 20) -> 127 */
static FAR u8 hr_save[544];
/* oamSetAttr against oamSet with the same sprite, on a patterned shadow: bytes
 * that differ per case -> 0 x 6, then an id of 128 changes nothing -> 0, then
 * oam_max_id after a write to sprite 77 from 0 -> 77 */
u16 r_setattr[8];
static FAR u8 hr_want[544];
/* The patterned shadow of the two vectors above: byte j = (start + j * step) | orv,
 * by addition (a multiply per byte made these loops cost 8 frames each). */
static void hr_fill(u8 start, u8 step, u8 orv) {
    u16 j;
    u8 v = start;
    for (j = 0; j < 544; j++) {
        oamMemory[j] = v | orv;
        v += step;
    }
}
/* the setters rewritten in assembly on 2026-10-09 (sprites, scroll, pads) */
u16 r_fast[16];
/* oamPlaceWorld (issue #165): eight 32x32 sprites around the four edges of
 * the screen, camera at (100, 50) */
u16 r_world[12];
u16 r_worldo[8];
/* a computed VRAM address a BG register cannot hold is counted (and fires WDM $03) */
u16 r_bgaddr[2];
extern u16 bg_address_refused;
/* a refused audio call is counted (and fires WDM $01): slot 64 does not exist -> delta 1, code AUDIO_ERR_INVALID_ID */
u16 r_audtrip[2];
extern u16 audio_error_count;
extern u8 audio_error_last;
/* The screen-on check of the DMA routines: dma_unsafe_count moves by one for a transfer
 * started with the screen on in active display, and by none with the screen off or in VBlank */
u16 r_dmachk[4];
/* ...and by one for a transfer started in VBlank that runs past its end (the
 * end check), once per call however many passes the call makes */
u16 r_dmaend[7];
extern u8 console_force_blanked;
static const u16 dmachk_color = 0x7FFF;
/* oamSetBatch: x/y only (tile and attribute bytes kept, size bits kept), the
 * ninth bit set and cleared, tile and attr, one of them, a start that is not
 * on a byte of the high table, a batch cut at 127, count 0 and a bad id */
u16 r_batch[11];
static const u8 w_rev[8] = { 7, 6, 5, 4, 3, 2, 1, 0 };
static const u8 w_bad[8] = { 0, 200, 1, 8, 3, 3, 6, 255 };
static s16 w_x[8];
static s16 w_y[8];
static u8 w_tile[8];
static u8 w_attr[8];
static u8 w_seen[8];
static const s16 w_sx[8] = { 0, -31, -32, 255, 256, 100, 100, 100 };   /* wanted on screen */
static const s16 w_sy[8] = { 0,  10,  10, 223, 100, 224, -31, -32 };
/* A batch written before `order` existed: eight initializers, as the
 * documentation of 0.49 shows it. It must still compile under the build's
 * -Werror, and `order` must be 0 (2026-10-10: it did not compile). */
static u8 w_old_seen[2];
static const OamWorldBatch w_old = { w_sx, w_sy, w_rev, w_rev, w_old_seen, 108, 2, 32 };

/* oamPlaceWorld with `big`: ten sprites of two sizes (16 small, 32 large) in
 * ONE order, on sprites 90-99 (part of byte 22 of the high table, all of 23
 * and 24: a first and a last group the batch covers in part). Camera at
 * (100, 50). On screen: 0 (small, 0, 0), 1 (large, x = -31), 3 (large,
 * x = -17: a small one there would be hidden), 4 (large, 255, 223), 5 (small),
 * 7 (large, y = -31). Hidden: 2 (small, x = -16), 6 (large, y = 224), 8
 * (small, y = -16), 9 (small, x = 256). Each call is compared byte for byte
 * with a C model of the contract (the ten entries, the three bytes of the
 * high table, visible[]), and a few bytes are pinned by hand as well. */
u16 r_worldm[8];
static const s16 m_sx[10] = { 0, -31, -16, -17, 255, 240, 100, 100, 100, 256 };
static const s16 m_sy[10] = { 0,  10,  10,  20, 223, 100, 224, -31, -16,   0 };
static const u8 m_big[10] = { 0, 1, 0, 2, 255, 0, 1, 1, 0, 0 };   /* any value but 0 is large */
static const u8 m_rev[10] = { 9, 8, 7, 6, 5, 4, 3, 200, 1, 0 };  /* slot 7: not a sprite */
static s16 m_x[10];
static s16 m_y[10];
static u8 m_tile[10];
static u8 m_attr[10];
static u8 m_seen[10];
static FAR u8 m_eseen[10];
static FAR u8 m_exp[43];      /* the ten entries, then bytes 22-24 of the high table */
static FAR u8 m_save[43];
static FAR u8 m_hid[10];

static void m_hide(u16 slot)
{
    u16 id = 90 + slot, sh = (id & 3) << 1, hb = 40 + (id >> 2) - 22;
    m_exp[slot * 4] = 0x01;
    m_exp[slot * 4 + 1] = 0xF0;
    m_exp[hb] = (u8)((m_exp[hb] & ~(3 << sh)) | (1 << sh));   /* x bit set, small */
    m_hid[slot] = 1;
}

static void m_model(const u8 *order, u16 cx, u16 cy)
{
    u16 i, spr, id, o, sz, tx, ty, xs, sh, hb;
    for (i = 0; i < 40; i++) m_exp[i] = oamMemory[90 * 4 + i];
    for (i = 0; i < 3; i++) m_exp[40 + i] = oamMemory[512 + 22 + i];
    for (i = 0; i < 10; i++) {
        m_eseen[i] = m_seen[i];
        m_hid[i] = 0;
    }
    for (i = 0; i < 10; i++) {
        spr = order ? order[i] : i;
        if (spr >= 10) {
            m_hide(i);
            continue;
        }
        sz = m_big[spr] ? 32 : 16;
        tx = (u16)m_x[spr] - (u16)(cx - sz);
        ty = (u16)m_y[spr] - (u16)(cy - sz);
        if (tx == 0 || tx >= 256 + sz || ty == 0 || ty >= 224 + sz) {
            m_hide(i);
            m_eseen[spr] = 0;
            continue;
        }
        id = 90 + i;
        o = i * 4;
        sh = (id & 3) << 1;
        hb = 40 + (id >> 2) - 22;
        xs = tx - sz;
        m_exp[o] = (u8)xs;
        m_exp[o + 1] = (u8)(ty - sz);
        m_exp[o + 2] = m_tile[spr];
        m_exp[o + 3] = m_attr[spr];
        m_exp[hb] = (u8)((m_exp[hb] & ~(3 << sh))
                         | ((xs & 0x8000) ? (1 << sh) : 0)
                         | (m_big[spr] ? (2 << sh) : 0));
        m_eseen[spr] = 1;
    }
}

/* the bytes that differ from the model (a hidden entry's tile and attr are
 * not part of the contract) */
static u16 m_compare(void)
{
    u16 i, bad = 0;
    for (i = 0; i < 40; i++) {
        if (m_hid[i >> 2] && (i & 3) >= 2) continue;
        if (oamMemory[90 * 4 + i] != m_exp[i]) bad++;
    }
    for (i = 0; i < 3; i++)
        if (oamMemory[512 + 22 + i] != m_exp[40 + i]) bad++;
    for (i = 0; i < 10; i++)
        if (m_seen[i] != m_eseen[i]) bad++;
    return bad;
}

static u16 m_seen_mask(void)
{
    u16 i, m = 0;
    for (i = 0; i < 10; i++) m |= (u16)(m_seen[i] == 1) << i;
    return m;
}

static void test_world_mixed(void)
{
    static OamWorldBatch mb;
    u8 flag = oam_update_flag;
    u16 i;
    for (i = 0; i < 40; i++) m_save[i] = oamMemory[90 * 4 + i];
    for (i = 0; i < 3; i++) m_save[40 + i] = oamMemory[512 + 22 + i];
    for (i = 0; i < 10; i++) {
        m_x[i] = m_sx[i] + 100;
        m_y[i] = m_sy[i] + 50;
        m_tile[i] = (u8)(0x40 + i);
        m_attr[i] = (u8)(0x20 | i);
        m_seen[i] = 0xEE;
    }
    /* every size bit of the three bytes set first: the call must clear the
     * small ones and the hidden ones */
    for (i = 0; i < 3; i++) oamMemory[512 + 22 + i] |= 0xAA;
    mb.x = m_x; mb.y = m_y; mb.tile = m_tile; mb.attr = m_attr; mb.visible = m_seen;
    mb.first_id = 90; mb.count = 10; mb.size = 16;
    mb.order = 0; mb.big = m_big; mb.size_big = 32;
    m_model(0, 100, 50);
    oamPlaceWorld(&mb, 100, 50);
    r_worldm[0] = m_compare();                                           /* 0 */
    r_worldm[1] = oamMemory[91 * 4] | (oamMemory[91 * 4 + 1] << 8);      /* $E1, 10 */
    r_worldm[2] = (oamMemory[512 + 22] & 0xF0) | (oamMemory[512 + 23] << 8);  /* $C0, $2D */
    r_worldm[3] = oamMemory[512 + 24] | ((m_seen_mask() & 0xFF) << 8);  /* $59; 0,1,3,4,5,7 seen: $BB */
    /* the same sprites by `order`: a reversal, slot 7 not a sprite (hidden,
     * small), sprite 2 named by no slot (its visible byte untouched) */
    for (i = 0; i < 10; i++) m_seen[i] = 0xEE;
    for (i = 0; i < 3; i++) oamMemory[512 + 22 + i] |= 0xAA;
    mb.order = m_rev;
    m_model(m_rev, 100, 50);
    oamPlaceWorld(&mb, 100, 50);
    r_worldm[4] = m_compare();                                           /* 0 */
    r_worldm[5] = (oamMemory[512 + 22] & 0xF0) | (oamMemory[512 + 23] << 8);  /* $50, $86 */
    r_worldm[6] = oamMemory[512 + 24] | ((m_seen_mask() & 0xFF) << 8);  /* $37; $BB (8 and 9 hidden) */
    /* sprite 2, named by no slot, keeps its visible byte; a batch written
     * before `big` existed (w_old, eight initialisers) has it 0 */
    r_worldm[7] = 0x0168 ^ ((m_seen[2] == 0xEE && (m_seen_mask() >> 8) == 0
                             && w_old.big == 0 && w_old.size_big == 0) ? 0 : 0xFFFF);
    for (i = 0; i < 40; i++) oamMemory[90 * 4 + i] = m_save[i];
    for (i = 0; i < 3; i++) oamMemory[512 + 22 + i] = m_save[40 + i];
    oam_update_flag = flag;
}

static void test_string(void) {
    u16 i;
    volatile u16 zero = 0;
    void FAR *p;
    char FAR *q;

    /* memcpy ROM -> FAR, 13 bytes at an odd address; the guard bytes stay */
    memset(s_far, 0xEE, 32);
    p = memcpy(s_far + 1, s_rom, 13);
    r_str[0] = s_far[0] | (s_far[1] << 8);        /* EE, 1 */
    r_str[1] = s_far[13] | (s_far[14] << 8);      /* 13, EE */
    r_str[2] = (p == (void FAR *)(s_far + 1));
    /* memcpy FAR -> plain, 12 bytes */
    memset(s_near, 0, 16);
    memcpy(s_near, s_far + 1, 12);
    r_str[3] = s_near[0] | (s_near[11] << 8);     /* 1, 12 */
    r_str[4] = s_near[12];                        /* untouched: 0 */
    /* memmove, dst above src: backward, 9 bytes */
    for (i = 0; i < 16; i++) s_near[i] = i;
    memmove(s_near + 3, s_near, 9);
    r_str[5] = s_near[3] | (s_near[11] << 8);     /* 0, 8 */
    r_str[6] = s_near[2] | (s_near[12] << 8);     /* 2, 12: neighbours intact */
    /* memmove, dst below src: forward, 8 bytes */
    for (i = 0; i < 16; i++) s_near[i] = i;
    memmove(s_near, s_near + 3, 8);
    r_str[7] = s_near[0] | (s_near[7] << 8);      /* 3, 10 */
    r_str[8] = s_near[8];                         /* 8 */
    /* memset: 7 bytes, then none */
    memset(s_near, 0x5A, 7);
    r_str[9] = s_near[6] | (s_near[7] << 8);      /* 5A, 10 */
    memset(s_near, 0x11, zero);
    r_str[10] = s_near[0];                        /* still 5A */
    /* strlen, on ROM and on an empty string */
    r_str[11] = strlen(s_hello);                  /* 5 */
    r_str[12] = strlen("");                       /* 0 */
    /* strcpy ROM -> FAR, terminator included */
    q = strcpy(s_buf, s_hello);
    r_str[13] = (u8)s_buf[4] | ((u8)s_buf[5] << 8);   /* 'O', 0 */
    r_str[14] = (q == (char FAR *)s_buf);
    /* strcmp: equal, before, after, shorter, and unsigned bytes */
    r_str[15] = (u16)strcmp(s_buf, s_hello);      /* 0 */
    r_str[16] = (u16)strcmp("ABC", "ABD");        /* -1 */
    r_str[17] = (u16)strcmp("ABD", "ABC");        /* 1 */
    r_str[18] = (u16)strcmp("AB", "ABC");         /* -'C' */
    r_str[19] = (u16)strcmp(s_hi, s_lo);          /* 0xF0 - 0x10 */
    /* strncpy: shorter source pads with zeros, longer one is cut and not
     * terminated */
    memset(s_buf, 0x7E, 16);
    strncpy(s_buf, "HI", 6);
    r_str[20] = (u8)s_buf[1] | ((u8)s_buf[2] << 8);   /* 'I', 0 */
    r_str[21] = (u8)s_buf[5] | ((u8)s_buf[6] << 8);   /* 0, 7E */
    strncpy(s_buf + 8, "ABCDEFGH", 4);
    r_str[22] = (u8)s_buf[11] | ((u8)s_buf[12] << 8); /* 'D', 7E */
    r_str[23] = 0x5712;                           /* the block ran to its end */
}

/* 32-bit division vectors (2026-10-11, the 16-iteration core): read by a
 * run-time index, so nothing folds; expected values from Python. */
static const u32 dv_ua[48] = {0x0UL, 0x1UL, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 0xFFFE0001UL, 0xFFFFFFFFUL, 0x7FFFFFFFUL, 0x6ED73UL, 0x6ED73UL, 0x6ED73UL, 0x5FFFFUL, 0x60000UL, 0xFFFFUL, 0x10000UL, 0x12345678UL, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 0x10000UL, 0xFFFFFFFFUL, 0xFFFFFFFEUL, 0xFFFFFFFFUL, 0x80000000UL, 0xDEADBEEFUL, 0xF4240UL, 0xF423FUL, 0x3UL, 0x8000UL, 0xFFFF0000UL, 0x510B2F6FUL, 0x85D441F8UL, 0x23ADUL, 0x93UL, 0x59UL, 0x99FB4CUL, 0x4UL, 0x6EUL, 0xF1BDBUL, 0x9B663UL, 0x2F53ABDCUL, 0x486FUL, 0x11FDUL, 0x197C5UL, 0xBEDFEE78UL, 0x49D4UL, 0x87UL, 0x12UL, 0x54UL, 0xE8UL};
static const u32 dv_ub[48] = {0x1UL, 0x1UL, 0x1UL, 0xFFFFUL, 0xFFFFUL, 0x8001UL, 0x8000UL, 0x1ACUL, 0x6UL, 0x7UL, 0x6UL, 0x6UL, 0xFFFFUL, 0xFFFFUL, 0x100UL, 0x10000UL, 0x10001UL, 0x10000UL, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 0x80000001UL, 0x7FFFFFFFUL, 0x12345UL, 0x3E8UL, 0x3E8UL, 0x5UL, 0x8001UL, 0xFFFFUL, 0xB606847BUL, 0xDUL, 0xB714UL, 0xADBDABUL, 0x5UL, 0x68UL, 0x19429UL, 0x1F81BUL, 0x1F552UL, 0x30ADUL, 0x2D46UL, 0x5387UL, 0x15C23425UL, 0x6UL, 0xF6UL, 0x9UL, 0x36A6UL, 0x7UL, 0xBD5FUL, 0xA8UL};
static const u32 dv_uq[48] = {0x0UL, 0x1UL, 0xFFFFFFFFUL, 0x10001UL, 0xFFFFUL, 0x1FFFCUL, 0xFFFFUL, 0x424UL, 0x12793UL, 0xFD59UL, 0xFFFFUL, 0x10000UL, 0x1UL, 0x1UL, 0x123456UL, 0xFFFFUL, 0xFFFFUL, 0x1UL, 0x1UL, 0x0UL, 0x1UL, 0x1UL, 0xC3B6UL, 0x3E8UL, 0x3E7UL, 0x0UL, 0x0UL, 0x10000UL, 0x0UL, 0xA4B6789UL, 0x0UL, 0x0UL, 0x11UL, 0x17B08UL, 0x0UL, 0x0UL, 0x7UL, 0x33UL, 0x10B9CUL, 0x0UL, 0x0UL, 0x43F6UL, 0xC6A245UL, 0x834UL, 0x0UL, 0x2UL, 0x0UL, 0x1UL};
static const u32 dv_ur[48] = {0x0UL, 0x0UL, 0x0UL, 0x0UL, 0x0UL, 0x3UL, 0x7FFFUL, 0x143UL, 0x1UL, 0x4UL, 0x5UL, 0x0UL, 0x0UL, 0x1UL, 0x78UL, 0xFFFFUL, 0x0UL, 0x0UL, 0x0UL, 0xFFFFFFFEUL, 0x7FFFFFFEUL, 0x1UL, 0x11CE1UL, 0x0UL, 0x3E7UL, 0x3UL, 0x8000UL, 0x0UL, 0x510B2F6FUL, 0x3UL, 0x23ADUL, 0x93UL, 0x4UL, 0xCUL, 0x4UL, 0x6EUL, 0x1669DUL, 0x3ECUL, 0x1334UL, 0x486FUL, 0x11FDUL, 0x1UL, 0x2AUL, 0x0UL, 0x87UL, 0x4UL, 0x54UL, 0x40UL};
static const s32 dv_sa[25] = {(s32)0xFFFFFFF9UL, (s32)0x7UL, (s32)0xFFFFFFF9UL, (s32)0x80000000UL, (s32)0x80000000UL, (s32)0x7FFFFFFFUL, (s32)0xFFFFFFFFUL, (s32)0xFFF9128DUL, (s32)0x6ED73UL, (s32)0xFFFE7960UL, (s32)0x0UL, (s32)0xFFFF0000UL, (s32)0xFFFEFFFFUL, (s32)0xFFD203AFUL, (s32)0x8A76UL, (s32)0xAA7D0CDDUL, (s32)0x5E52FEUL, (s32)0xE92A0EUL, (s32)0x49BBBB47UL, (s32)0xFF1DBEDDUL, (s32)0x666BBUL, (s32)0x7244196DUL, (s32)0x84B994EEUL, (s32)0x89741A8EUL, (s32)0x6377C0A1UL};
static const s32 dv_sb[25] = {(s32)0x2UL, (s32)0xFFFFFFFEUL, (s32)0xFFFFFFFEUL, (s32)0x1UL, (s32)0x1UL, (s32)0xFFFFFFFFUL, (s32)0x7FFFFFFFUL, (s32)0x1ACUL, (s32)0xFFFEEE90UL, (s32)0xFFFEEE90UL, (s32)0xFFFFFFFBUL, (s32)0xFFFFUL, (s32)0xFFFF0000UL, (s32)0xFFFFC282UL, (s32)0x8FUL, (s32)0x97UL, (s32)0x2C3315UL, (s32)0x9A759BAUL, (s32)0x54UL, (s32)0xFFFF9058UL, (s32)0x87UL, (s32)0xFFFFFFEEUL, (s32)0x67049A24UL, (s32)0xE0F965UL, (s32)0x351FUL};
static const s32 dv_sq[25] = {(s32)0xFFFFFFFDUL, (s32)0xFFFFFFFDUL, (s32)0x3UL, (s32)0x80000000UL, (s32)0x80000000UL, (s32)0x80000001UL, (s32)0x0UL, (s32)0xFFFFFBDCUL, (s32)0xFFFFFFFAUL, (s32)0x1UL, (s32)0x0UL, (s32)0xFFFFFFFFUL, (s32)0x1UL, (s32)0xBFUL, (s32)0xF7UL, (s32)0xFF6F06DEUL, (s32)0x2UL, (s32)0x0UL, (s32)0xE0B609UL, (s32)0x206UL, (s32)0xC23UL, (s32)0xF9A6E225UL, (s32)0xFFFFFFFFUL, (s32)0xFFFFFF7AUL, (s32)0x1DF5AUL};
static const s32 dv_sr[25] = {(s32)0xFFFFFFFFUL, (s32)0x1UL, (s32)0xFFFFFFFFUL, (s32)0x0UL, (s32)0x0UL, (s32)0x0UL, (s32)0xFFFFFFFFUL, (s32)0xFFFFFEBDUL, (s32)0x84D3UL, (s32)0xFFFF8AD0UL, (s32)0x0UL, (s32)0xFFFFFFFFUL, (s32)0xFFFFFFFFUL, (s32)0xFFFFE4B1UL, (s32)0x7DUL, (s32)0xFFFFFFEBUL, (s32)0x5ECD4UL, (s32)0xE92A0EUL, (s32)0x53UL, (s32)0xFFFFACCDUL, (s32)0x46UL, (s32)0x7UL, (s32)0xEBBE2F12UL, (s32)0xFF36A56CUL, (s32)0x12BBUL};
u16 r_div32_bad;    /* vectors whose quotient or remainder is wrong -> 0 */
u16 r_div32_n;      /* vectors run -> 73 */
static void part_div32(void) {
    u16 k;
    r_div32_bad = 0;
    r_div32_n = 0;
    for (k = 0; k < 48; k++) {
        if (dv_ua[k] / dv_ub[k] != dv_uq[k]) r_div32_bad++;
        if (dv_ua[k] % dv_ub[k] != dv_ur[k]) r_div32_bad++;
        r_div32_n++;
    }
    for (k = 0; k < 25; k++) {
        if (dv_sa[k] / dv_sb[k] != dv_sq[k]) r_div32_bad++;
        if (dv_sa[k] % dv_sb[k] != dv_sr[k]) r_div32_bad++;
        r_div32_n++;
    }
}

/* textPrintU16 (2026-10-11, digits by subtraction) and textPrintS16
 * (2026-10-25): the characters that land in the text buffer, and where the
 * cursor stops. */
u16 r_pu16_bad;     /* numbers printed wrong -> 0 */
u16 r_pu16_n;       /* numbers printed -> 19 */
extern u8 tilemapBuffer[];
static void chk_print(u16 v, u8 sgn, const char *want) {
    u16 k;
    u16 bad = 0;
    textSetPos(0, 20);
    textPrint("          ");
    textSetPos(0, 20);
    if (sgn)
        textPrintS16((s16)v);
    else
        textPrintU16(v);
    for (k = 0; want[k]; k++) {
        u16 cell = tilemapBuffer[(20 * 32 + k) * 2] | ((u16)tilemapBuffer[(20 * 32 + k) * 2 + 1] << 8);
        if ((cell & 0x03FF) != (u16)(text_config.font_tile - 32 + (u8)want[k])) bad = 1;
    }
    if (textGetX() != k) bad = 1;
    r_pu16_bad += bad;
    r_pu16_n++;
}
static void chk_pu16(u16 v, const char *want) { chk_print(v, 0, want); }
static void chk_ps16(s16 v, const char *want) { chk_print((u16)v, 1, want); }
static void part_pu16(void) {
    r_pu16_bad = 0;
    r_pu16_n = 0;
    chk_pu16(0, "0");       chk_pu16(7, "7");         chk_pu16(10, "10");
    chk_pu16(99, "99");     chk_pu16(100, "100");     chk_pu16(109, "109");
    chk_pu16(1000, "1000"); chk_pu16(9999, "9999");   chk_pu16(10000, "10000");
    chk_pu16(10001, "10001"); chk_pu16(30000, "30000"); chk_pu16(40005, "40005");
    chk_pu16(65535, "65535"); chk_pu16(60090, "60090");
    chk_ps16(0, "0");       chk_ps16(52, "52");       chk_ps16(-52, "-52");
    chk_ps16(32767, "32767"); chk_ps16(-32768, "-32768");
}

/* textPrint runs (2026-10-11, asm_textRun): a run that reaches the last
 * column, a newline inside a string, a character the font does not have.
 * The values are those the C loop gave. */
u16 r_trun_bad;     /* cells or cursor positions wrong -> 0 */
static u16 trun_cell(u16 col, u16 row) {
    u16 k = (row * 32 + col) * 2;
    return (u16)((tilemapBuffer[k] | ((u16)tilemapBuffer[k + 1] << 8)) & 0x03FF);
}
static void part_trun(void) {
    u16 f = (u16)(text_config.font_tile - 32);
    r_trun_bad = 0;
    textSetPos(0, 21); textPrint("                                ");
    textSetPos(0, 22); textPrint("          ");
    textSetPos(28, 21);
    textPrint("ABCDEF");                     /* three by the run, D on the last column, then the next row */
    if (trun_cell(28, 21) != f + 'A') r_trun_bad |= 1;
    if (trun_cell(30, 21) != f + 'C') r_trun_bad |= 2;
    if (trun_cell(31, 21) != f + 'D') r_trun_bad |= 4;
    if (trun_cell(0, 22) != f + 'E' || trun_cell(1, 22) != f + 'F') r_trun_bad |= 8;
    if (textGetX() != 2 || textGetY() != 22) r_trun_bad |= 16;
    textSetPos(3, 23);
    textPrint("xy\nz\x7Fw");                 /* a newline, and the last printable code */
    if (trun_cell(3, 23) != f + 'x' || trun_cell(4, 23) != f + 'y') r_trun_bad |= 32;
    if (trun_cell(0, 24) != f + 'z' || trun_cell(1, 24) != f + 0x7F || trun_cell(2, 24) != f + 'w') r_trun_bad |= 64;
    if (textGetX() != 3 || textGetY() != 24) r_trun_bad |= 128;
    textSetPos(0, 23); textPrint("        ");
    textSetPos(0, 24); textPrint("        ");
    textSetPos(0, 21); textPrint("                               ");
    textSetPos(0, 22); textPrint("    ");
}

/* tileBlitGlyph2bpp against a C reference of its contract: every shift,
 * with and without a right tile, whole and partial rows, on tiles that
 * already hold bits (the call ORs). r_glyph_ok counts the cases where the
 * assembly and the reference leave the same bytes (expected: all 32);
 * r_glyph_pin holds one case so that an expected value computed outside
 * this ROM pins the reference too. */
static FAR u8 gb_glyph[16];
static FAR u8 gb_t[16], gb_r[16], gb_rt[16], gb_rr[16];

static void glyph_ref(u8 FAR *t, u8 FAR *r, const u8 FAR *g,
                      u8 gr, u8 tr, u8 n, u8 sh)
{
    u8 k;
    for (k = 0; k < n; k++) {
        u8 p0 = g[(gr + k) * 2], p1 = g[(gr + k) * 2 + 1];
        u8 o = (u8)((tr + k) * 2);
        t[o] |= (u8)(p0 >> sh);
        t[o + 1] |= (u8)(p1 >> sh);
        if (r && sh) {
            r[o] |= (u8)(p0 << (8 - sh));
            r[o + 1] |= (u8)(p1 << (8 - sh));
        }
    }
}

static void test_glyph_blit(void)
{
    static const u8 shape[4][3] = { {0, 0, 8}, {0, 3, 5}, {3, 0, 5}, {1, 2, 5} };
    u8 i, sh, c, w, ok = 0;

    for (i = 0; i < 16; i++)
        gb_glyph[i] = (u8)(i * 37 + 11);
    for (sh = 0; sh < 8; sh++)
        for (c = 0; c < 4; c++) {
            {
                u8 same = 1;
                w = (u8)((sh + c) & 1);     /* each shape with and without a right tile */
                for (i = 0; i < 16; i++) {
                    gb_t[i] = gb_rt[i] = (u8)((i * 13) & 0x5A);
                    gb_r[i] = gb_rr[i] = (u8)((i * 7) & 0xA5);
                }
                tileBlitGlyph2bpp(gb_t, w ? gb_r : (u8 FAR *)0, gb_glyph,
                                  shape[c][0], shape[c][1], shape[c][2], sh);
                glyph_ref(gb_rt, w ? gb_rr : (u8 FAR *)0, gb_glyph,
                          shape[c][0], shape[c][1], shape[c][2], sh);
                for (i = 0; i < 16; i++)
                    if (gb_t[i] != gb_rt[i] || gb_r[i] != gb_rr[i])
                        same = 0;
                ok += same;
                if (sh == 3 && c == 3)      /* w is 0 here: shift 3 keeps the right part */
                    for (i = 0; i < 16; i++) {
                        r_glyph_pin[i] = gb_t[i];
                        r_glyph_pin[16 + i] = gb_r[i];
                    }
            }
        }
    r_glyph_ok = ok;
}

/* nmiSetLag (2026-10-25): four NMIs the main thread does not wait for are
 * four lag frames, and the lag callback runs on each; cleared, it runs on
 * none. */
u16 r_lagcb_lags;   /* lag frames counted by the NMI handler -> 4 */
u16 r_lagcb_calls;  /* lag callback calls over the same frames -> 4 */
u16 r_lagcb_after;  /* calls once cleared, over two more lag frames -> 0 */
static u16 lagcb_n;
extern volatile u16 lag_frame_counter;
static void lag_tick(void) { lagcb_n++; }
static void part_lagcb(void) {
    u16 lag0, f0;
    nmiSetLag(lag_tick);
    f0 = frame_count;
    while (frame_count == f0) { }          /* start on a frame boundary (a lag frame too) */
    lagcb_n = 0;
    lag0 = lag_frame_counter;
    f0 = frame_count;
    while ((u16)(frame_count - f0) < 4) { }
    r_lagcb_lags = (u16)(lag_frame_counter - lag0);
    r_lagcb_calls = lagcb_n;
    nmiSetLag(0);
    f0 = frame_count;
    while ((u16)(frame_count - f0) < 2) { }
    r_lagcb_after = (u16)(lagcb_n - r_lagcb_calls);
}

int main(void) {

    /* audio v2 first: audioInit blocks on the APU boot + driver upload
     * (the longest single step of the fixture — see STEPS in
     * test_libtest.py). Known DSP vectors for the spc-dump probe:
     * ADSR(15,7,7,8) packs to $FF/$E8 (the pitch_mod bow-stroke pair). */
    r_aud_init = audioInit();              /* AUDIO_OK: the handshake answered */
    r_apu_boot_again = apuWaitBoot();      /* the IPL is gone: 1, bounded (2026-10-03) */
    r_audio_ready = audioIsReady();
    audioSetVolume(100);
    r_audio_vol = audioGetVolume();
    audioSetVoiceVolume(2, 80, 40);
    audioSetVoiceVolumePitch(3, 101, 0x0C00);   /* the centre by default; the pitch is set again below */
    audioSetVoicePitch(3, 0x1234);
    audioSetADSR(1, 15, 7, 7, 8);
    audioSetGain(4, 0x5A);
    /* volume and pitch in one command (the driver's VSET, 2026-10-13), split
     * by the voice's pan. Voice 5 (bits 2 and 0 of its number) hard left,
     * voice 7 (all three bits) hard right with both values clamped, voice 4
     * at pan 11 (weight 12: the driver's multiply, 100 * 12 / 16 = 75 right,
     * 25 left); voice 3, above, at the centre nobody set (101: 50 right, 51 left).
     * The manifest audio_v2 reads the four registers of each voice. */
    audioSetVoicePan(5, AUDIO_PAN_LEFT);
    audioSetVoiceVolumePitch(5, 77, 0x2ABC);
    audioSetVoicePan(7, AUDIO_PAN_RIGHT);
    audioSetVoiceVolumePitch(7, 200, 0x7FFF);
    audioSetVoicePan(4, 11);
    audioSetVoiceVolumePitch(4, 100, 0x0800);

    /* phase 2: stream the beep into ARAM, then key it on voice 0
     * (round-robin starts there). Probe asserts the ARAM bytes, the
     * directory entry, and the playing voice's DSP state. */
    r_audio_load = audioLoadSample(0, beep_brr, 9, 0);
    {
        /* The stream itself (three bytes an exchange since 2026-10-10): a
         * pattern no byte of which is 0, loaded right after the beep, at
         * $0B09. The loads below overwrite its first 513 bytes only; the
         * manifest reads the rest, and the byte after its end. */
        u16 k;
        for (k = 0; k < 770; k++) pat_brr[k] = (u8)((k * 7 + 3) | 1);
        r_audio_load770 = audioLoadSample(1, pat_brr, 770, 0);
        audioUnloadSample(1);
        r_audio_load10 = audioLoadSample(1, pat_brr + 760, 10, 0);   /* $0B09-$0B12 */
        audioUnloadSample(1);
    }
    r_audio_load513 = audioLoadSample(1, big_brr, 513, 0);
    audioUnloadSample(1);              /* give the 513 bytes back: the memory vectors below count them */
    r_audio_load512 = audioLoadSample(1, big_brr, 512, 0);
    audioUnloadSample(1);
    r_audio_free = audioGetFreeMemory();
    {
        AudioSample s;
        if (audioGetSampleInfo(0, &s) == AUDIO_OK) {
            r_audio_addr = s.spcAddress;
        }
    }
    r_audio_voice = audioPlaySampleEx(0, 127, AUDIO_PAN_CENTER, 0x1000);

    /* phase 3: hall on voice 0's beep + live envelope readback. The
     * echo values are arbitrary-but-distinct probe vectors. */
    audioSetEcho(3, 40, 20, 20);
    r_audio_free_echo = audioGetFreeMemory();
    {
        static const s8 fir[8] = { 96, 0, 0, 0, 0, 0, 0, 0 };
        audioSetEchoFilter(fir);
    }
    audioEnableEcho(0x01);
    {
        AudioVoiceState vs;
        audioGetVoiceState(0, &vs);
        r_audio_active = vs.active;
    }

    part_math_anim();
    part_collision_sram();
    part_objects_irq();
    part_div32();
    part_pu16();
    part_trun();
    part_lagcb();


    coverage_bank_bytes();
    coverage_lot_b();
    coverage_lot_c();

    /* --- L2c: window registers, asserted from luna's PPU view. Left in
     * their final state: nothing below touches $2123-$212F. --- */
    windowInit();
    windowDisableAll();
    windowSetPos(WINDOW_1, 40, 200);
    windowSetPos(WINDOW_2, 8, 16);
    windowEnable(WINDOW_1, LAYER_BG1 | LAYER_OBJ);   /* w12sel 02, wobjsel 02 */
    windowEnable(WINDOW_2, LAYER_BG3 | WINDOW_MATH);  /* w34sel 08, wobjsel 82 */
    windowSetInvert(WINDOW_1, LAYER_BG1, 1);          /* w12sel 03 */
    windowSetLogic(LAYER_BG2, WINDOW_LOGIC_XOR);      /* wbglog 08 */
    windowSetLogic(LAYER_OBJ, WINDOW_LOGIC_AND);      /* wobjlog 01 */
    windowSetMainMask(LAYER_BG1 | LAYER_OBJ);        /* tmw 11 */
    windowSetSubMask(LAYER_BG3);                      /* tsw 04 */
    windowDisable(WINDOW_2, WINDOW_MATH);              /* wobjsel 02 */
    windowSplit(100);                                  /* W1 0..99, W2 100..255 */
    windowCentered(WINDOW_2, 64);                      /* W2 96..159 */

    {
        u8 i;
        for (i = 0; i < 64; i++)
            t_px[i] = (u8)(i * 37 + 11);
        tileEncode2bpp(t_px, r_tile2);
        tileEncode4bpp(t_px, r_tile4);
        tileEncode8bpp(t_px, r_tile8);
        for (i = 0; i < 64; i++)
            t_px[i] = 0;
        t_px[0] = 5;
        tileEncode4bpp(t_px, r_tile4_dot);
    }

    test_glyph_blit();

    test_string();

    test_world_mixed();

    /* Sprites 100-102, which nothing else in this ROM uses, and the upload
     * flag put back: the OAM the probe reads at the end was placed there by
     * earlier blocks (some through dmaCopyOam), and an upload of the shadow
     * from here would replace it. */
    {
        u8 flag = oam_update_flag;
        oamSetXY(100, 300, 100);          /* ninth X bit set */
        r_oamget[0] = oamGetX(100);       /* 300 */
        r_oamget[1] = oamGetY(100);       /* 100 */
        oamSetXY(101, 0, 0);
        r_oamget[2] = oamGetX(101);       /* 0 */
        r_oamget[3] = oamGetY(101);       /* 0 */
        oamHide(102);
        r_oamget[4] = oamGetX(102);       /* 257 */
        r_oamget[5] = oamGetY(102);       /* 240 */
        r_oamget[6] = oamGetX(200);       /* invalid id: 0 */
        r_oamget[7] = 0x0A00 | oamGetY(200);  /* 0, and the block ran */
        /* oamHideRange against the loop of oamHide it replaces, on a shadow
         * with a pattern in every byte (sizes and ninth bits included): the
         * same bytes everywhere, edges inside a byte of the high table
         * (3+9, 5+3), whole bytes (4+8), the clamp at 128, one sprite, an id
         * past the end, a count of 0, all 128, and 91 from 30 (past 64: the
         * two passes of the low table). */
        {
            static const u8 hr_first[11] = {0, 3, 4, 5, 125, 127, 128, 10, 40, 0, 30};
            static const u8 hr_count[11] = {1, 9, 8, 3, 10, 1, 5, 0, 32, 128, 91};
            u8 c;
            u16 j, k, last;
            for (j = 0; j < 544; j++) hr_save[j] = oamMemory[j];
            for (c = 0; c < 11; c++) {
                hr_fill((u8)(c * 11), 37, 0x02);
                last = hr_first[c] + hr_count[c];
                if (last > 128) last = 128;
                for (k = hr_first[c]; k < last; k++) {      /* the definition, written out */
                    oamMemory[k << 2] = 1;
                    oamMemory[(k << 2) + 1] = 240;
                    oamMemory[512 + (k >> 2)] |= (u8)(1 << ((k & 3) << 1));
                }
                for (j = 0; j < 544; j++) hr_want[j] = oamMemory[j];
                hr_fill((u8)(c * 11), 37, 0x02);
                for (k = hr_first[c]; k < last; k++) oamHide(k);   /* and oamHide() itself */
                k = 0;
                for (j = 0; j < 544; j++) if (oamMemory[j] != hr_want[j]) k++;
                r_hrange[c] = k;
                hr_fill((u8)(c * 11), 37, 0x02);
                oamHideRange(hr_first[c], hr_count[c]);
                k = 0;
                for (j = 0; j < 544; j++) if (oamMemory[j] != hr_want[j]) k++;
                r_hrange[c] += k;
            }
            oam_max_id = 0;
            oamHideRange(120, 20);
            r_hrange[11] = oam_max_id;
            {
                static const u16 sa_id[6]   = {0, 5, 63, 64, 126, 127};
                static const u16 sa_x[6]    = {0, 255, 256, 300, 511, 17};
                static const u16 sa_y[6]    = {0, 240, 100, 7, 255, 223};
                static const u16 sa_tile[6] = {0, 0x1FF, 0x100, 0x0AB, 0x0FF, 0x155};
                static const u16 sa_pal[6]  = {0, 7, 3, 5, 1, 6};
                static const u16 sa_pri[6]  = {0, 3, 1, 2, 3, 0};
                static const u16 sa_fl[6]   = {0, 0xC0, 0x40, 0x80, 0xC0, 0x00};
                for (c = 0; c < 6; c++) {
                    hr_fill((u8)(c * 7), 29, 0x01);
                    oamSet(sa_id[c], sa_x[c], sa_y[c], sa_tile[c], sa_pal[c], sa_pri[c], sa_fl[c]);
                    for (j = 0; j < 544; j++) hr_want[j] = oamMemory[j];
                    hr_fill((u8)(c * 7), 29, 0x01);
                    oamSetAttr(sa_id[c], sa_x[c], sa_y[c], sa_tile[c],
                               OAM_ATTR(sa_tile[c], sa_pal[c], sa_pri[c], sa_fl[c]));
                    k = 0;
                    for (j = 0; j < 544; j++) if (oamMemory[j] != hr_want[j]) k++;
                    r_setattr[c] = k;
                }
                for (j = 0; j < 544; j++) hr_want[j] = oamMemory[j];
                oamSetAttr(128, 1, 2, 3, 4);
                k = 0;
                for (j = 0; j < 544; j++) if (oamMemory[j] != hr_want[j]) k++;
                r_setattr[6] = k;
                oam_max_id = 0;
                oamSetAttr(77, 10, 10, 10, 0x30);
                r_setattr[7] = oam_max_id;
            }
            for (j = 0; j < 544; j++) oamMemory[j] = hr_save[j];
        }
        /* the ninth x bit and the size bit of neighbours in one byte of the
         * high table (sprites 104-107) do not disturb each other */
        oamSetX(104, 300);
        oamSetX(105, 20);
        oamSetSize(105, 1);
        oamSetXY(106, 511, 7);
        oamSetSize(104, 1);
        oamSetX(104, 40);                 /* clears its x bit, keeps its size */
        oamSetSize(106, 0);
        r_fast[0] = oamGetX(104);         /* 40 */
        r_fast[1] = oamGetX(105);         /* 20 */
        r_fast[2] = oamGetX(106);         /* 511 */
        r_fast[3] = oamMemory[512 + 26];  /* sprites 104-107: size 104, size 105, x 106, and 107 still hidden (x = 257) = 0x02 | 0x08 | 0x10 | 0x40 */
        oamSetY(107, 0);
        r_fast[4] = oamMemory[107 * 4 + 1] | (oamGetY(106) << 8);   /* 0, 7 */
        oamSetX(128, 5);                  /* not sprites: nothing may move */
        oamSetY(300, 5);
        oamSetXY(128, 5, 5);
        oamSetSize(128, 1);
        oamSet(128, 5, 5, 1, 1, 1, 0);
        r_fast[5] = oamMemory[512 + 27] | (oamMemory[512 + 31] << 8);  /* untouched since oamInit hid every sprite at x = 257: 0x55, 0x55 */
        oam_update_flag = 0;
        oamSetXY(104, 40, 1);
        r_fast[6] = (oam_update_flag != 0);   /* 1: any non-zero value is the flag */
        oam_update_flag = flag;
    }
    {
        /* scroll: a layer number of 4 or more is ignored; each setter marks
         * its layer */
        u16 x3 = bgGetScrollX(3);
        u16 y0 = bgGetScrollY(0);
        bgSetScroll(3, 0x1234, 0x0567);
        r_fast[7] = bgGetScrollX(3) ^ bgGetScrollY(3);      /* 0x1234 ^ 0x0567 */
        bgSetScroll(4, 0x7777, 0x7777);
        bgSetScrollX(200, 0x7777);
        bgSetScrollY(4, 0x7777);
        r_fast[8] = bgGetScrollX(3) + bgGetScrollY(0) - y0; /* still 0x1234 */
        bgSetScrollX(2, 0x0042);
        bgSetScrollY(2, 0x0099);
        r_fast[9] = bgGetScrollX(2) | (bgGetScrollY(2) << 8);  /* 0x9942 */
        bgSetScroll(3, x3, 0);
        bgSetScroll(2, 0, 0);
    }
    {
        /* Sprites 110-117 (two of byte 27 of the high table, all of byte 28,
         * two of byte 29); every sprite is hidden at x = 257 since oamInit,
         * so those bytes start at $55. On screen: 0, 1 (partly, on the left),
         * 3 (the last pixel, bottom right), 6 (partly, at the top). Hidden:
         * 2 (one pixel further left than 1), 4 (x = 256), 5 (y = 224),
         * 7 (one line further up than 6). */
        static OamWorldBatch wb;
        u8 flag = oam_update_flag;
        u8 before;
        u16 i;
        for (i = 0; i < 8; i++) {
            w_x[i] = w_sx[i] + 100;
            w_y[i] = w_sy[i] + 50;
            w_tile[i] = 0x10 + i;
            w_attr[i] = 0x30 | i;
            w_seen[i] = 0xEE;
        }
        wb.x = w_x; wb.y = w_y; wb.tile = w_tile; wb.attr = w_attr; wb.visible = w_seen;
        wb.first_id = 110; wb.count = 8; wb.size = 32;
        oam_update_flag = 0;
        oamPlaceWorld(&wb, 100, 50);
        r_world[0] = oamMemory[110 * 4] | (oamMemory[110 * 4 + 1] << 8);   /* 0, 0 */
        r_world[1] = oamMemory[111 * 4] | (oamMemory[111 * 4 + 1] << 8);   /* $E1 (x = -31), 10 */
        r_world[2] = oamMemory[113 * 4] | (oamMemory[113 * 4 + 1] << 8);   /* 255, 223 */
        r_world[3] = oamMemory[116 * 4] | (oamMemory[116 * 4 + 1] << 8);   /* 100, $E1 (y = -31) */
        r_world[4] = oamMemory[112 * 4] | (oamMemory[112 * 4 + 1] << 8);   /* hidden: 1, 240 */
        r_world[5] = oamMemory[113 * 4 + 2] | (oamMemory[113 * 4 + 3] << 8);   /* tile $13, attr $33 */
        r_world[6] = oamMemory[512 + 27] | (oamMemory[512 + 28] << 8);     /* $45, $51 */
        r_world[7] = oamMemory[512 + 29] | ((oam_update_flag != 0) << 8);  /* $54, flag set */
        r_world[8] = 0;
        for (i = 0; i < 8; i++) r_world[8] |= (u16)w_seen[i] << i;         /* 1,1,0,1,0,0,1,0 = 75 */
        /* a batch that runs past sprite 127 stops there; no `visible` */
        wb.visible = 0; wb.first_id = 126; wb.count = 5; wb.size = 8;
        before = oamMemory[512];
        oamPlaceWorld(&wb, 100, 50);
        r_world[9] = oamMemory[127 * 4] | ((oamMemory[512] == before) << 8);   /* sprite 1 of the batch, 8 pixels wide at x = -31: hidden (x byte 1); byte 512, where a 129th sprite would land, untouched */
        r_world[10] = w_seen[0] | (w_seen[1] << 8);                        /* unchanged: 1, 1 */
        r_world[11] = 0x0165;
        /* `order`, a reversal: slot 110 shows sprite 7 and slot 117 sprite 0.
         * The arrays did not move; visible[] is still indexed by the sprite. */
        for (i = 0; i < 8; i++) w_seen[i] = 0xEE;
        wb.visible = w_seen; wb.first_id = 110; wb.count = 8; wb.size = 32;
        wb.order = w_rev;
        oamPlaceWorld(&wb, 100, 50);
        r_worldo[0] = oamMemory[117 * 4] | (oamMemory[117 * 4 + 1] << 8);  /* sprite 0: 0, 0 */
        r_worldo[1] = oamMemory[116 * 4] | (oamMemory[116 * 4 + 1] << 8);  /* sprite 1: $E1, 10 */
        r_worldo[2] = oamMemory[114 * 4] | (oamMemory[114 * 4 + 1] << 8);  /* sprite 3: 255, 223 */
        r_worldo[3] = oamMemory[114 * 4 + 2] | (oamMemory[114 * 4 + 3] << 8);  /* its tile $13, attr $33 */
        r_worldo[4] = oamMemory[110 * 4] | (oamMemory[110 * 4 + 1] << 8);  /* sprite 7: hidden, 1, 240 */
        r_worldo[5] = 0;
        for (i = 0; i < 8; i++) r_worldo[5] |= (u16)w_seen[i] << i;        /* by sprite: 75, as without order */
        /* order bytes out of range (200, 8, 255) hide their slot and touch
         * no array; sprite 3 shown twice is two slots with the same picture */
        for (i = 0; i < 8; i++) w_seen[i] = 0xEE;
        wb.order = w_bad;
        oamPlaceWorld(&wb, 100, 50);
        r_worldo[6] = (oamMemory[111 * 4] == 1 && oamMemory[111 * 4 + 1] == 240)            /* slot 1: 200 */
                    | ((oamMemory[113 * 4] == 1 && oamMemory[113 * 4 + 1] == 240) << 1)     /* slot 3: 8 */
                    | ((oamMemory[117 * 4] == 1 && oamMemory[117 * 4 + 1] == 240) << 2)     /* slot 7: 255 */
                    | ((oamMemory[114 * 4] == 255 && oamMemory[115 * 4] == 255) << 3)       /* slots 4 and 5: sprite 3 */
                    | ((w_seen[2] == 0xEE && w_seen[4] == 0xEE && w_seen[5] == 0xEE && w_seen[7] == 0xEE) << 4)  /* never named: untouched */
                    | ((w_seen[0] == 1 && w_seen[1] == 1 && w_seen[3] == 1 && w_seen[6] == 1) << 5);
        /* the old form: no order, slot 108 shows sprite 0 (camera at 0: on
         * screen at 0, 0) and slot 109 sprite 1 (x = -31) */
        oamPlaceWorld(&w_old, 0, 0);
        r_worldo[7] = 0x0167
                    ^ ((oamMemory[108 * 4] == 0 && oamMemory[108 * 4 + 1] == 0
                        && oamMemory[109 * 4] == 0xE1 && w_old.order == 0) ? 0 : 0xFFFF);
        wb.order = 0;
        for (i = 108; i < 128; i++) oamHide(i);
        oam_update_flag = flag;
    }
    {
        /* Sprites 100-107: bytes 25 and 26 of the high table start at $AA (size
         * bits set, x bits clear); tile $AA, attribute $BB. */
        static OamBatch bt;
        static s16 bt_x[8], bt_y[8];
        static u8 bt_tile[8], bt_attr[8];
        u8 flag = oam_update_flag;
        u8 before;
        u16 i;
        for (i = 100; i < 108; i++) {
            oamMemory[i * 4 + 2] = 0xAA;
            oamMemory[i * 4 + 3] = 0xBB;
        }
        oamMemory[512 + 25] = 0xAA;
        oamMemory[512 + 26] = 0xAA;
        bt.x = bt_x; bt.y = bt_y; bt.tile = 0; bt.attr = 0;
        bt.first_id = 100; bt.count = 4;
        bt_x[0] = 10; bt_x[1] = 300; bt_x[2] = -1; bt_x[3] = 511;
        bt_y[0] = 5; bt_y[1] = 6; bt_y[2] = 7; bt_y[3] = 8;
        oam_update_flag = 0;
        oamSetBatch(&bt);
        r_batch[0] = oamMemory[400] | (oamMemory[401] << 8);          /* 10, 5 */
        r_batch[1] = oamMemory[404] | (oamMemory[405] << 8);          /* 300 & $FF, 6 */
        r_batch[2] = oamMemory[408] | (oamMemory[409] << 8);          /* -1: $FF, 7 */
        r_batch[3] = oamMemory[412] | (oamMemory[413] << 8);          /* 511: $FF, 8 */
        r_batch[4] = oamMemory[402] | (oamMemory[403] << 8);          /* tile and attr kept: $AA, $BB */
        r_batch[5] = oamMemory[512 + 25] | ((oam_update_flag != 0) << 8);   /* $AA | x bits of 1, 2, 3 = $FE, flag */
        bt_x[0] = 1; bt_x[1] = 2; bt_x[2] = 3; bt_x[3] = 4;
        oamSetBatch(&bt);
        r_batch[6] = oamMemory[512 + 25] | (oamMemory[512 + 26] << 8);   /* x bits cleared, size bits and the next byte kept: $AA, $AA */
        /* tile and attr, from sprite 102: two bytes of the high table */
        bt.tile = bt_tile; bt.attr = bt_attr; bt.first_id = 102;
        bt_x[0] = 261; bt_x[1] = 6; bt_x[2] = 300; bt_x[3] = 7;
        bt_y[0] = 9; bt_y[1] = 10; bt_y[2] = 11; bt_y[3] = 12;
        bt_tile[0] = 1; bt_tile[1] = 2; bt_tile[2] = 3; bt_tile[3] = 4;
        bt_attr[0] = 0x10; bt_attr[1] = 0x20; bt_attr[2] = 0x30; bt_attr[3] = 0x40;
        oamSetBatch(&bt);
        r_batch[7] = (oamMemory[410] == 1 && oamMemory[411] == 0x10 && oamMemory[408] == 5 && oamMemory[409] == 9)
                   | ((oamMemory[414] == 2 && oamMemory[415] == 0x20) << 1)
                   | ((oamMemory[422] == 4 && oamMemory[423] == 0x40) << 2)
                   | ((oamMemory[512 + 25] == 0xBA) << 3)
                   | ((oamMemory[512 + 26] == 0xAB) << 4)
                   | ((oamMemory[404] == 2) << 5)                     /* sprite 101: not in the batch */
                   | ((oamMemory[426] == 0xAA) << 6);                 /* sprite 106 too */
        /* one of the two pointers */
        bt.first_id = 100; bt.count = 2; bt.attr = 0;
        bt_tile[0] = 7; bt_tile[1] = 8; bt_x[0] = 50; bt_x[1] = 60;
        oamSetBatch(&bt);
        r_batch[8] = (oamMemory[402] == 7 && oamMemory[403] == 0xBB)
                   | ((oamMemory[406] == 8 && oamMemory[407] == 0xBB) << 1);
        bt.tile = 0; bt.attr = bt_attr; bt.count = 1; bt_attr[0] = 0x21;
        oamSetBatch(&bt);
        r_batch[8] |= (oamMemory[402] == 7 && oamMemory[403] == 0x21) << 2;   /* 7 */
        /* a batch from 126 of five stops at 127; count 0 and an id that is
         * not a sprite write nothing and do not raise the flag */
        bt.tile = 0; bt.attr = 0; bt.first_id = 126; bt.count = 5;
        bt_x[1] = 77;
        before = oamMemory[512 + 32];
        oamSetBatch(&bt);
        r_batch[9] = (oamMemory[127 * 4] == 77 && oamMemory[512 + 32] == before)
                   | ((oam_max_id == 127) << 1);                      /* 3 */
        oam_update_flag = 0;
        bt.count = 0; bt.first_id = 100;
        oamSetBatch(&bt);
        bt.count = 3; bt.first_id = 128;
        oamSetBatch(&bt);
        r_batch[10] = (oam_update_flag == 0) | ((oamMemory[402] == 7) << 1);   /* 3 */
        for (i = 100; i < 108; i++) oamHide(i);
        oamHide(126);
        oamHide(127);
        oam_update_flag = flag;
    }
    {
        /* In active display (REG_HVBJOY bit 7 clear) with the shadow saying screen on,
         * then screen off, then in VBlank. Colour 255, two bytes: the same transfer. */
        u8 shadow = console_force_blanked;
        u16 before;

        WaitForVBlank();
        while (REG_HVBJOY & 0x80) { }
        console_force_blanked = 0;
        WaitForVBlank();
        while (REG_HVBJOY & 0x80) { }
        before = dma_unsafe_count;
        dmaCopyCGram((const u8 *)&dmachk_color, 255, 2);
        r_dmachk[0] = dma_unsafe_count - before;           /* 1 */
        console_force_blanked = 1;
        before = dma_unsafe_count;
        dmaCopyCGram((const u8 *)&dmachk_color, 255, 2);
        r_dmachk[1] = dma_unsafe_count - before;           /* 0: screen off */
        console_force_blanked = 0;
        WaitForVBlank();
        before = dma_unsafe_count;
        dmaCopyCGram((const u8 *)&dmachk_color, 255, 2);
        r_dmachk[2] = dma_unsafe_count - before;           /* 0: in VBlank */
        r_dmachk[3] = 0x0D4A;
        console_force_blanked = shadow;
    }
    {
        /* The END of the transfer: each one starts in VBlank, after
         * WaitForVBlank(), so the start check passes; the long ones run past
         * the end of VBlank and lose their tail. Destinations leave words
         * $6000-$67FF alone (VRAM_CASES of test_libtest.py): a 0xF000-byte
         * fill is 0x7800 words, from $6800 it wraps round to $5FFF.
         * Overscan off for the block (part_ppu turned it on, test_libtest.py
         * reads it back): the 37-line VBlank of a 224-line display. */
        u8 shadow = console_force_blanked;
        u16 before;

        videoSetOverscan(0);
        console_force_blanked = 0;
        WaitForVBlank();
        WaitForVBlank();
        before = dma_unsafe_count;
        dmaFillVRAM(0, 0x6800, 0xF000);
        r_dmaend[0] = dma_unsafe_count - before;           /* 1: two passes, counted once */
        console_force_blanked = 1;
        WaitForVBlank();
        before = dma_unsafe_count;
        dmaFillVRAM(0, 0x6800, 0xF000);
        r_dmaend[1] = dma_unsafe_count - before;           /* 0: screen off */
        console_force_blanked = 0;
        WaitForVBlank();
        before = dma_unsafe_count;
        dmaCopyVram((const u8 *)&dmachk_color, 0x6800, 2048);
        r_dmaend[2] = dma_unsafe_count - before;           /* 0: fits in VBlank */
        WaitForVBlank();
        before = dma_unsafe_count;
        dmaCopyVram((const u8 *)&dmachk_color, 0x6800, 0x8000);
        r_dmaend[3] = dma_unsafe_count - before;           /* 1: too big */
        WaitForVBlank();
        before = dma_unsafe_count;
        dmaCopyVram((const u8 *)&dmachk_color, 0x6800, 4096);
        r_dmaend[4] = dma_unsafe_count - before;           /* 0: 4 KB still fits */
        WaitForVBlank();
        before = dma_unsafe_count;
        dmaCopyVramMode7((const u8 *)&dmachk_color, 0x4000, (const u8 *)&dmachk_color, 0x4000);
        r_dmaend[5] = dma_unsafe_count - before;           /* 1: two passes, counted once */
        r_dmaend[6] = 0x0E4D;
        console_force_blanked = shadow;
        videoSetOverscan(1);
    }
    {
        u16 before = audio_error_count;
        u8 rc = audioLoadSample(64, (const u8 *)&before, 9, 0);
        r_audtrip[0] = (audio_error_count - before) | ((u16)rc << 8);    /* 1, AUDIO_ERR_INVALID_ID */
        r_audtrip[1] = audio_error_last | 0x0A00;
    }
    {
        volatile u16 odd = 0x1010;
        u16 before = bg_address_refused;
        bgSetGfxPtr(3, odd);                                  /* BG4 base: not a multiple of 0x1000 */
        bgSetMapPtr(3, odd, 0);                               /* nor of 0x400 */
        r_bgaddr[0] = bg_address_refused - before;            /* 2 */
        odd = 0x2000;
        bgSetGfxPtr(3, odd);
        bgSetMapPtr(3, (u16)(odd + 0x400), 0);
        r_bgaddr[1] = (bg_address_refused - before) | 0x0A00; /* still 2 */
    }
    /* pads: no button is down in this ROM. The macros, the functions behind
     * them, and an index out of range (functions only) */
    r_fast[10] = padHeld(0) | padPressed(1) | padReleased(0);          /* 0 */
    r_fast[11] = (padHeld)(1) | (padPressed)(0) | (padHeld)(9) | (padPressed)(200) | padReleased(5);  /* 0 */
    r_fast[12] = 0xFA57;

    {
        u16 leg, k;
        setScreenOff();
        mr_load_far();   /* (F), above */
        r_mapwalk = 0;
        for (leg = 0; leg < 6; leg++) {
            for (k = 0; k < mw_n[leg]; k++) {
                map_cam_x += (s16)mw_dx[leg] * 8;
                map_cam_y += (s16)mw_dy[leg] * 8;
                mapUpdate();
                mapVblank();
                r_mapwalk++;
            }
        }
        r_mram_f[3] = mapGetMetaTilesProp(map_cam_x, map_cam_y);  /* cell (35,6): id 623 */
    }

    r_done      = 0xBEEF;

    setScreenOn();
    while (1) {
        WaitForVBlank();
    }
    return 0;
}
