/*
 * apustreambench: the apustream module on a generated stream (run.py writes
 * scenario.h and stream.asm): 23 KB in entries of 18..189 bytes over two ROM
 * banks, the receiver busy TICK_WORK iterations a 50 Hz tick, the vblank
 * part skipped one frame in LATE (a CPU late; with LATE_ACTIVE the active
 * part is skipped instead, so the vblank after it commits nothing, the
 * probe's frozen frame), the tick's phase moved by a
 * delay of PH loops before the handshake starts the receiver's timer.
 * What run.py reads: r_fin (frames to the last entry done), r_boot, r_done,
 * r_vmax / r_vdur / r_vdots (the vblank part's end line, lines and dots, worst
 * case), the module's counters, and the APU RAM.
 *
 * With STOP_AT, the stream is stopped at that frame (apuStreamStop() in the
 * vblank) and, STOP_HDR 1, the current entry's header code is left on port 3
 * (as HDMA leaves it when its last line was a header), STOP_HDR 2 another
 * entry's; then r_tk0 / r_tk1 are the receiver's tick count read on its
 * ports 2 and 122 frames later: a receiver whose tick goes on counts about
 * 100 (NTSC) or 120 (PAL) between them.
 *
 * With PERFRAME, the first PERFRAME frames are recorded: the receiver's ports
 * at each vblank (r_pf_*: what the picture carried) and the line where its
 * tick count changed during the next picture (watched from the end of the
 * frame's work to line 220), and r_pf_cum: the rows the receiver had stored
 * by that vblank, counted by the module's own state after its commit (the
 * bytes of the entries done, over 3, plus the resume row of the entry the
 * acknowledge names). The ports alone cannot say it: they name the entry by
 * a 6-bit tag, and the entries of two banks open out of push order.
 */
#include <snes.h>
#include <snes/apustream.h>
#include "scenario.h"

extern const ApuStreamEntry bench_entries[];
extern const u16 bench_thr[];

u16 r_boot, r_fin, r_frames, r_done, r_vmax, r_v0, r_vdur, r_vdots, r_vcal;
u32 r_vsum;                  /* the vblank part's dots, summed while the stream runs */
u16 r_vn;
u16 r_pushed;
u16 r_tk0, r_tk1;
u16 tickets[NENT];
u16 r_doneframe[NENT];      /* frame each entry was seen done: the order they opened in */
#if PERFRAME
/* PERFRAME frames at the start of each vblank: the receiver's code ($2143)
 * and rows ($2140) of the current entry, and its tick count's low byte
 * ($2141): what the picture just gone carried */
u8 r_pf_code[PERFRAME], r_pf_rows[PERFRAME], r_pf_tick[PERFRAME];
/* and the line where the tick count changed during the picture, watched from
 * the end of the frame's work (r_pf_from) to line 220; 255: not seen there */
u8 r_pf_tline[PERFRAME], r_pf_from[PERFRAME];
/* rows stored by the receiver up to each vblank, read after the commit */
u16 r_pf_cum[PERFRAME];
u16 r_pf_vdots[PERFRAME];      /* the vblank part's dots, each frame */
extern FAR u16 g_r, a_cpl;      /* the module's state: resume row, entry complete */
static u16 vh_v, vh_h;
static void read_vh(void);

static void watch_tick(void)
{
    u8 t0;
    u16 f = r_frames - 1;
    t0 = REG_APUIO1;
    read_vh();
    r_pf_from[f] = (u8)vh_v;
    r_pf_tline[f] = 255;
    while (vh_v < 220) {
        if (REG_APUIO1 != t0) {
            r_pf_tline[f] = (u8)vh_v;
            break;
        }
        read_vh();
    }
}
#endif
ApuStreamStats r_stats;

#ifndef REPEAT
#define REPEAT 1
#endif
#ifndef NFRAMES
#define NFRAMES 900
#endif
#ifndef ORDERS
#define ORDERS 0
#endif
#define NPUSH (NENT * REPEAT)
#if ORDERS
u16 r_oreq, r_ofull, r_oack, r_omaxq;
u16 r_lat[16];
static u16 oreqf[1024];      /* the frame each order was requested */
static u16 owant;            /* orders still to request in this burst */

static u8 ord_val(u16 k)
{
    return (u8)((k * 7 + 0x5A) | 1);
}

extern FAR u16 o_done, o_ack1;   /* the module's counters: acknowledges seen, by ord */
static u16 vd0, va0;

/* Before the vblank part: the module's counters */
static void orders_pre(void)
{
    vd0 = o_done;
    va0 = o_ack1;
}

/* After it: each order acknowledged meanwhile was taken in this vblank (seen
 * by the step at its end) or in the one before (seen by the step at its
 * start, the ports having been read in between); delay = that vblank minus
 * the frame of the request (1: the first vblank after it) */
static void orders_post(void)
{
    u16 n, first, i, t, l;
    n = o_done - vd0;
    first = o_ack1 - va0;
    for (i = 0; i < n; i++) {
        t = r_frames - (i < first ? 1 : 0);
        l = t - oreqf[r_oack];
        if (l > 15)
            l = 15;
        r_lat[l]++;
        r_oack++;
    }
}

static void orders_frame(void)
{
    u16 q;
    if (r_frames >= 1 && r_frames <= ORD_LAST && (r_frames % ORDERS) == 0)
        owant += ORD_BURST;
    while (owant && r_oreq < 1024) {
        if (!apuStreamOrder((u8)r_oreq, (u8)(0x80 | (r_oreq >> 8)), ord_val(r_oreq))) {
            r_ofull++;
            break;
        }
        oreqf[r_oreq] = r_frames;
        r_oreq++;
        owant--;
    }
    q = apuStreamOrders();
    if (q > r_omaxq)
        r_omaxq = q;
}
#endif

static const ApuStreamConfig cfg = { 1, 2, 3, 0, TICK_WORK };

/* V and H counters, latched together */
#if !PERFRAME
static u16 vh_v, vh_h;
#endif
static void read_vh(void)
{
    u16 v, h;
    (void)REG_STAT78;
    (void)REG_SLHV;
    h = REG_OPHCT;
    h |= (u16)(REG_OPHCT & 1) << 8;
    v = REG_OPVCT;
    v |= (u16)(REG_OPVCT & 1) << 8;
    vh_v = v;
    vh_h = h;
}

static void refill(void)
{
    while (r_pushed < NPUSH && apuStreamFree()) {
#if REPEAT > 1
        apuStreamPush(&bench_entries[r_pushed % NENT], 0);
#else
        tickets[r_pushed] = apuStreamPush(&bench_entries[r_pushed], bench_thr[r_pushed]);
#endif
        r_pushed++;
    }
}

#if GUARD_LOG
static u16 seen;            /* entries before it all seen done */
static void note_done(void)
{
    u16 k;
    for (k = seen; k < r_pushed; k++) {
        if (!r_doneframe[k] && apuStreamDone(tickets[k]))
            r_doneframe[k] = r_frames + 1;
    }
    while (seen < r_pushed && r_doneframe[seen])
        seen++;
}
#endif

#if STOP_AT
/* the receiver's tick count, read on its ports ($F5/$F6), high byte checked twice */
static u16 port_ticks(void)
{
    u8 hi, lo;
    do {
        hi = REG_APUIO2;
        lo = REG_APUIO1;
    } while (hi != REG_APUIO2);
    return ((u16)hi << 8) | lo;
}

static void stop_and_count(void)
{
    u16 k;
    u8 code;
    apuStreamStop();
    code = REG_APUIO3 & 0xBF;                   /* the receiver's current entry code (bit 6: its order acknowledge) */
    if (STOP_HDR == 1)
        REG_APUIO3 = code;
    else if (STOP_HDR == 2)
        REG_APUIO3 = 0x80 | ((code + 2) & 0x3F);
    for (k = 0; k < 2; k++)
        WaitForVBlank();
    r_tk0 = port_ticks();
    for (k = 0; k < 120; k++)
        WaitForVBlank();
    r_tk1 = port_ticks();
}
#endif

static void vblank_part(void)
{
    u16 v0, h0, dots;
#if ORDERS
    orders_pre();
#endif
    read_vh();
    v0 = vh_v;
    h0 = vh_h;
    apuStreamVblank();
    read_vh();
#if ORDERS
    orders_post();
#endif
    if (v0 > r_v0)
        r_v0 = v0;
    if (vh_v > r_vmax)
        r_vmax = vh_v;
    if (vh_v - v0 > r_vdur)
        r_vdur = vh_v - v0;
    dots = (vh_v - v0) * 341 + vh_h - h0;
    if (dots > r_vdots)
        r_vdots = dots;
#if PERFRAME
    if (r_frames && r_frames <= PERFRAME)
        r_pf_vdots[r_frames - 1] = dots;
#endif
    if (!r_fin) {               /* while the stream runs */
        r_vsum += dots;
        r_vn++;
    }
}

int main(void)
{
    u16 i, n;
    consoleInit();
    setScreenOn();
    r_boot = apuStreamLoadReceiver();
    n = 0;
    while (REG_APUIO0 != 0xA5) {
        if (++n == 0) {
            r_boot |= 2;
            break;
        }
    }
    for (i = 0; i < PH; i++)
        n++;
    r_boot |= apuStreamInit(&cfg) << 4;
    refill();
    WaitForVBlank();
    {   /* the measure's own cost: the two reads with nothing between */
        u16 v0, h0;
        read_vh();
        v0 = vh_v;
        h0 = vh_h;
        read_vh();
        r_vcal = (vh_v - v0) * 341 + vh_h - h0;
    }
    vblank_part();
    apuStreamUpdate();
    refill();
    for (i = 0; i < NFRAMES; i++) {
        WaitForVBlank();
#if PERFRAME
        if (r_frames < PERFRAME) {
            u8 c;
            do {
                c = REG_APUIO3;
                r_pf_rows[r_frames] = REG_APUIO0;
            } while (c != REG_APUIO3);
            r_pf_code[r_frames] = c;
            r_pf_tick[r_frames] = REG_APUIO1;
        }
#endif
        r_frames++;
#if STOP_AT
        if (i == STOP_AT) {
            stop_and_count();
            r_done = 0xC0DE;
            while (1)
                WaitForVBlank();
        }
#endif
#if LATE && !LATE_ACTIVE
        if (i % LATE)                           /* the vblank part missed (an NMI lag) */
            vblank_part();
#else
        vblank_part();
#endif
#if LATE && LATE_ACTIVE
        if ((i + 1) % LATE)                     /* the active part late: the next vblank commits nothing */
            apuStreamUpdate();
#else
        apuStreamUpdate();
#endif
#if GUARD_LOG
        note_done();
#endif
#if ORDERS
        orders_frame();
#endif
        refill();
#if PERFRAME
        if (r_frames <= PERFRAME) {
            r_pf_cum[r_frames - 1] = (u16)(apuStreamBytes() / 3) + (a_cpl ? 0 : g_r);
            watch_tick();
        }
#endif
        if (!r_fin && r_pushed == NPUSH && !apuStreamPending())
            r_fin = r_frames;
    }
    apuStreamGetStats(&r_stats);
    apuStreamStop();
    r_done = 0xC0DE;
    while (1)
        WaitForVBlank();
    return 0;
}
