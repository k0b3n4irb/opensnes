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
 */
#include <snes.h>
#include <snes/apustream.h>
#include "scenario.h"

extern const ApuStreamEntry bench_entries[];
extern const u16 bench_thr[];

u16 r_boot, r_fin, r_frames, r_done, r_vmax, r_v0, r_vdur, r_vdots, r_vcal;
u16 r_pushed;
u16 tickets[NENT];
u16 r_doneframe[NENT];      /* frame each entry was seen done: the order they opened in */
ApuStreamStats r_stats;

static const ApuStreamConfig cfg = { 1, 2, 3, 0, TICK_WORK };

/* V and H counters, latched together */
static u16 vh_v, vh_h;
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
    while (r_pushed < NENT && apuStreamFree()) {
        tickets[r_pushed] = apuStreamPush(&bench_entries[r_pushed], bench_thr[r_pushed]);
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

static void vblank_part(void)
{
    u16 v0, h0, dots;
    read_vh();
    v0 = vh_v;
    h0 = vh_h;
    apuStreamVblank();
    read_vh();
    if (v0 > r_v0)
        r_v0 = v0;
    if (vh_v > r_vmax)
        r_vmax = vh_v;
    if (vh_v - v0 > r_vdur)
        r_vdur = vh_v - v0;
    dots = (vh_v - v0) * 341 + vh_h - h0;
    if (dots > r_vdots)
        r_vdots = dots;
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
    for (i = 0; i < 900; i++) {
        WaitForVBlank();
        r_frames++;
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
        refill();
        if (!r_fin && r_pushed == NENT && !apuStreamPending())
            r_fin = r_frames;
    }
    apuStreamGetStats(&r_stats);
    apuStreamStop();
    r_done = 0xC0DE;
    while (1)
        WaitForVBlank();
    return 0;
}
