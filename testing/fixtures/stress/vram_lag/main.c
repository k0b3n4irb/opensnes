/*
 * The VRAM queue on lag frames (stress fixture): vramQueuePublish(),
 * vramQueueFlushLag() from the nmiSetLag() callback, vramQueueReclaim(),
 * against vramQueueFlush() / vramQueueFlushUntil() and the pushes.
 *
 * Every entry carries a serial number s. Its source is a RAM buffer of its
 * own (64 of them, used in turn) filled with s, written to VRAM region
 * s % 16 (128 bytes each, from word VBASE), 2 to 128 bytes long. Regions
 * overlap from one serial to the one 16 later, so the order of the sends
 * shows in VRAM. A shadow of the 16 regions is updated at each push, in
 * push order: after a full flush (in force blank) VRAM must equal it word
 * for word.
 *   - An entry is pushed with its buffer holding INCOMPLETE, then filled:
 *     a lag frame that sends an entry nobody published (or half-written)
 *     leaves INCOMPLETE in VRAM.
 *   - Once the test knows an entry was sent (vram_queue_sent, read right
 *     before every main call, or the entry left the queue in a main flush),
 *     its buffer is filled with POISON: an entry sent again leaves POISON
 *     in VRAM.
 *   - The lag-frame callback checks each entry it sent against the serial
 *     its buffer was pushed for: not POISON (sent twice), not INCOMPLETE
 *     (not published), size and address of that serial (not two entries'
 *     fields mixed, as a move under it would give), serial above every one
 *     sent before (queue order).
 *   - After each main call, the count and the cost are checked against the
 *     test's own record of what is still queued.
 *
 * Main phase: a loop shaped as the header teaches (WaitForVBlank,
 * vramQueueFlushUntil, vramQueuePublish, a step of 1 to 4 frames,
 * vramQueueReclaim, guarded pushes), the step itself made of random pushes,
 * publications, vramQueueReclaim() and vramQueueFlushUntil() calls with
 * random gaps, so that the lag-frame NMIs land inside each of them. One lag
 * frame in eight calls vramQueueFlushLag() only after the blank has ended:
 * it must send nothing (HVBJOY).
 * Then: the screen off with a publication pending while the CPU writes VRAM
 * itself across lag frames (nothing may be sent: the canary must read
 * back); the queue emptied by hand (after lag frames sent, and before) and
 * by vramQueueClear() with a publication pending; main flushes followed by
 * pushes and no publication (nothing may be sent); vramQueueFlush() after
 * lag frames sent part of the queue (nothing sent twice); a hammer phase, a full
 * queue of tiny entries and main calls back to back, the lag frames sending
 * a few entries each, so that they land inside vramQueueFlushUntil() and
 * vramQueueReclaim() while these move the queue; and a bandwidth phase that
 * fills the queue with 128-byte entries and waits four frames, to count
 * what lag frames send.
 *
 * Read by vram_lag.toml (NTSC) and testing/manifests/stress_vram_lag_pal.toml.
 */
#include <snes.h>
#include <snes/vramqueue.h>

#define VBASE       0x2000u     /* the 16 regions, 64 words each */
#define NREG        16u
#define REG_WORDS   64u
#define NBUF        64u
#define BUF_WORDS   64u
#define INCOMPLETE  0xBAD0u
#define POISON      0xDEADu
#define CANARY      0x6000u     /* word address of the force-blank canary */
#define CANARY_N    600u
#define TURNS       420u
#define BUDGET      3000u       /* the guarded pushes' budget */

FAR u16 buf[NBUF * BUF_WORDS];
FAR u16 shadow[NREG * REG_WORDS];

static u16 line;                /* 262 NTSC, 312 PAL */
static u16 rng_x = 0xACE1;
static u16 next_serial;         /* the next entry pushed */
static u16 oldest;              /* serial of the entry at the head of the queue */
static u16 poisoned;            /* entries from the head already poisoned */

u16 r_bad;                      /* VRAM words unlike the shadow           -> 0 */
u16 r_poison;                   /* ... of them POISON (sent twice)        -> 0 */
u16 r_incomplete;               /* ... of them INCOMPLETE (unpublished)   -> 0 */
u16 r_count_bad;                /* count unlike the record after a call   -> 0 */
u16 r_cost_bad;                 /* cost unlike the record after a call    -> 0 */
u16 r_refused;                  /* pushes refused with a free slot        -> 0 */
u16 r_verifies;                 /* full comparisons made */
u16 r_turns;
u16 r_lags;                     /* lag frames */
u16 r_lag_sends;                /* lag frames that sent something */
u16 r_lag_entries;              /* entries sent by lag frames */
u16 r_late_calls;               /* vramQueueFlushLag() after the blank */
u16 r_late_sent;                /* ... entries they sent                  -> 0 */
u16 r_until_skip;               /* main FlushUntil calls after a lag send */
u16 r_reclaimed;                /* entries vramQueueReclaim() dropped */
u16 r_canary_bad;               /* canary words wrong (force blank)       -> 0 */
u16 r_fb_sent;                  /* entries sent while the screen was off  -> 0 */
u16 r_hand_bad;                 /* the hand-emptied count phase           -> 0 */
u16 r_clear_bad;                /* the vramQueueClear() phase             -> 0 */
u16 r_bw_lags;                  /* bandwidth phase: lag frames that sent */
u16 r_bw_bytes_max;             /* ... most bytes sent on one lag frame */
u32 r_bw_bytes;                 /* ... bytes sent on lag frames, total */
u32 r_lag_bytes;                /* main phase: bytes sent on lag frames */
u16 r_nmi_dup;                  /* lag-sent entry whose buffer was POISON -> 0 */
u16 r_nmi_incomplete;           /* ... was INCOMPLETE (not published)     -> 0 */
u16 r_nmi_torn;                 /* ... fields of two entries (half moved) -> 0 */
u16 r_nmi_order;                /* ... serial not above every one sent    -> 0 */
u16 r_stale_sent;               /* sent with no publication pending       -> 0 */
u16 r_hammer_lags;              /* lag frames of the hammer phase */
u16 r_done;                     /* 0xC0DE at the end */

static volatile u16 lag_bytes_last;
static u16 buf_base;            /* offset of buf[0] in bank $7E */
static u16 buf_serial[NBUF];    /* the serial each buffer was pushed for */
static u16 nmi_last;            /* highest serial a lag frame sent, + 1 */
static u8 forced_size;          /* bandwidth phase: every entry 128 bytes */
static u8 hammer;               /* hammer phase: entries of 2 to 8 bytes */
static u16 lag_line;            /* the line given to vramQueueFlushLag() */

/* VRAM read: the latch is loaded before the address moves, so the first
 * word read after VMADD is a dummy (fullsnes, RDVRAML/H: the prefetch is
 * filled after a VMADD write and before each increment; snesdev wiki, PPU
 * registers, VMDATALREAD) */
static void vram_read_at(u16 addr)
{
    volatile u8 d;
    REG_VMAIN = 0x80;
    REG_VMADDL = (u8)addr;
    REG_VMADDH = (u8)(addr >> 8);
    d = REG_RDVRAML;
    d = REG_RDVRAMH;
    (void)d;
}

static u16 vram_read(void)
{
    u16 w = REG_RDVRAML;
    w |= (u16)REG_RDVRAMH << 8;
    return w;
}

static u16 rng(void)
{
    u16 x = rng_x;
    x ^= x << 7;
    x ^= x >> 9;
    x ^= x << 8;
    rng_x = x;
    return x;
}

static void delay(u16 n)
{
    volatile u16 i;
    for (i = 0; i < n; i++) { }
}

static u16 size_words(u16 s)
{
    if (forced_size) return 64;
    if (hammer) return (u16)(1 + (s & 3));
    return (u16)(1 + ((s * 37u + (s >> 3)) & 63u));
}

static void fill(u16 s, u16 value)
{
    u16 b = (s & (NBUF - 1)) * BUF_WORDS;
    u16 n = size_words(s);
    u16 i;
    for (i = 0; i < n; i++) buf[b + i] = value;
}

static void on_lag(void)
{
    u16 s0, n, i, bytes;
    r_lags++;
    if ((r_lags & 7) == 7) {
        /* late: the blank is over before the call */
        while (REG_HVBJOY & 0x80) { }
        r_late_calls++;
        r_late_sent += vramQueueFlushLag(lag_line);
        return;
    }
    s0 = vram_queue_sent;
    n = vramQueueFlushLag(lag_line);
    if (n) {
        bytes = 0;
        for (i = s0; i < s0 + n; i++) {
            /* each entry sent: the buffer its source names, the serial
             * pushed with it, and the fields against that serial */
            u16 b = (u16)(vram_queue_src[i] - buf_base) >> 7;
            u16 ser = buf_serial[b & (NBUF - 1)];
            u16 w = buf[(b & (NBUF - 1)) * BUF_WORDS];
            if (w == POISON) r_nmi_dup++;
            else if (w == INCOMPLETE) r_nmi_incomplete++;
            if (vram_queue_size[i] != size_words(ser) * 2
                || vram_queue_addr[i] != VBASE + (ser & (NREG - 1)) * REG_WORDS)
                r_nmi_torn++;
            if ((u16)(ser + 1) <= nmi_last || (u16)(ser - oldest) >= 0x8000u)
                r_nmi_order++;
            nmi_last = ser + 1;
            bytes += vram_queue_size[i];
        }
        lag_bytes_last = bytes;
        r_lag_sends++;
        r_lag_entries += n;
        r_lag_bytes += bytes;
        if (forced_size) {
            r_bw_lags++;
            r_bw_bytes += bytes;
            if (bytes > r_bw_bytes_max) r_bw_bytes_max = bytes;
        }
    }
}

/* n entries left the queue (sent, by a lag frame or a main flush) */
static void retire(u16 n)
{
    while (n) {
        fill(oldest, POISON);
        oldest++;
        n--;
    }
    poisoned = 0;
}

/* the entries a lag frame sent: an entry sent again shows POISON */
static void poll_sent(void)
{
    u16 sent = vram_queue_sent;
    if (sent > vram_queue_count) return;    /* emptied by hand: not a count of these */
    while (poisoned < sent) {
        fill(oldest + poisoned, POISON);
        poisoned++;
    }
}

static void check_state(void)
{
    u16 s, cost;
    if (vram_queue_count != (u16)(next_serial - oldest)) r_count_bad++;
    cost = 0;
    for (s = oldest; s != next_serial; s++) cost += size_words(s) * 2 + VRAM_QUEUE_ENTRY_COST;
    if (vram_queue_cost != cost) r_cost_bad++;
}

static void push_one(u16 budget)
{
    u16 s = next_serial;
    u16 r = s & (NREG - 1);
    u16 n = size_words(s);
    u16 i, ok;
    const u8 *src = (const u8 *)&buf[(s & (NBUF - 1)) * BUF_WORDS];
    if (vramQueueFree() == 0) return;
    fill(s, INCOMPLETE);
    if (budget)
        ok = vramQueuePushWithin(src, VBASE + r * REG_WORDS, n * 2, VRAM_QUEUE_ROW, budget);
    else
        ok = vramQueuePush(src, VBASE + r * REG_WORDS, n * 2, VRAM_QUEUE_ROW);
    if (!ok) {
        if (!budget) r_refused++;
        return;
    }
    buf_serial[s & (NBUF - 1)] = s;
    fill(s, s);                 /* complete only now, before any publication */
    for (i = 0; i < n; i++) shadow[r * REG_WORDS + i] = s;
    next_serial++;
}

static void do_until(void)
{
    u16 before;
    poll_sent();
    before = vram_queue_count;
    if (vram_queue_sent) r_until_skip++;
    retire(before - vramQueueFlushUntil(line));
    check_state();
}

static void do_reclaim(void)
{
    u16 before, left;
    poll_sent();
    before = vram_queue_count;
    left = vramQueueReclaim();
    r_reclaimed += before - left;
    retire(before - left);
    check_state();
}

static void do_flush(void)
{
    u16 before;
    poll_sent();
    before = vram_queue_count;
    vramQueueFlush();
    retire(before);
    check_state();
}

/* force blank, flush all, VRAM against the shadow */
static void verify(void)
{
    u16 r, i, w;
    setScreenOff();
    do_flush();
    REG_VMAIN = 0x80;
    for (r = 0; r < NREG; r++) {
        vram_read_at(VBASE + r * REG_WORDS);
        for (i = 0; i < REG_WORDS; i++) {
            w = vram_read();
            if (w != shadow[r * REG_WORDS + i]) {
                r_bad++;
                if (w == POISON) r_poison++;
                if (w == INCOMPLETE) r_incomplete++;
            }
        }
    }
    r_verifies++;
    setScreenOn();
}

static void step(u16 frames)
{
    u16 start = getFrameCount();
    while ((u16)(getFrameCount() - start) < frames) {
        switch (rng() & 7) {
        case 0: case 1: case 2: case 3:
            push_one(0);
            break;
        case 4:
            vramQueuePublish();
            break;
        case 5:
            do_reclaim();
            if (rng() & 1) vramQueuePublish();
            break;
        case 6:
            do_until();
            if (rng() & 1) vramQueuePublish();
            break;
        default:
            poll_sent();
            break;
        }
        delay(rng() & 127);
    }
}

static void phase_force_blank(void)
{
    u16 i, w, k;
    for (k = 0; k < 20; k++) push_one(0);
    vramQueuePublish();
    setScreenOff();
    REG_VMAIN = 0x80;
    REG_VMADDL = (u8)CANARY;
    REG_VMADDH = (u8)(CANARY >> 8);
    for (i = 0; i < CANARY_N; i++) {
        REG_VMDATAL = (u8)i;
        REG_VMDATAH = (u8)(i >> 8);
        delay(40);              /* about four frames for the whole canary */
    }
    if (vram_queue_sent) r_fb_sent++;
    vram_read_at(CANARY);
    for (i = 0; i < CANARY_N; i++) {
        w = vram_read();
        if (w != i) r_canary_bad++;
    }
    setScreenOn();
    verify();
}

/* the queue emptied while a publication is pending: mode 0 by hand
 * (count = 0) after lag frames sent entries, mode 1 by vramQueueClear(),
 * mode 2 by hand before any lag frame sent. What is pushed after goes, all
 * of it, and only at the main flush: the lag frames send nothing of it */
static void phase_hand(u8 mode)
{
    u16 k, guard, sent;
    u16 *bad = mode == 1 ? &r_clear_bad : &r_hand_bad;
    verify();                   /* empty queue, VRAM = shadow */
    WaitForVBlank();
    for (k = 0; k < 12; k++) push_one(0);
    vramQueuePublish();
    guard = getFrameCount();
    if (mode != 2)
        while (vram_queue_sent < 6 && (u16)(getFrameCount() - guard) < 20) { }
    if (mode == 1) {
        vramQueueClear();
    } else {
        vram_queue_count = 0;   /* by hand, the publication still pending */
        vram_queue_cost = 0;
    }
    sent = vram_queue_sent;
    if (mode == 0 ? sent < 6 : sent != 0) (*bad)++;
    /* what was sent is in VRAM, the rest never will be: VRAM is the truth */
    oldest = next_serial;
    poisoned = 0;
    setScreenOff();
    {
        u16 r, i, w;
        REG_VMAIN = 0x80;
        for (r = 0; r < NREG; r++) {
            vram_read_at(VBASE + r * REG_WORDS);
            for (i = 0; i < REG_WORDS; i++) {
                w = vram_read();
                shadow[r * REG_WORDS + i] = w;
            }
        }
    }
    setScreenOn();
    for (k = 0; k < 3; k++) push_one(0);
    /* lag frames: nothing published covers these three */
    guard = getFrameCount();
    while ((u16)(getFrameCount() - guard) < 3) { }
    if (vram_queue_sent != sent) (*bad)++;
    k = r_bad;
    verify();                   /* vramQueueFlush must send the three */
    if (r_bad != k) (*bad)++;
}

/* a main flush cancels the publication: nothing pushed after it goes on a
 * lag frame until the next vramQueuePublish() */
static void phase_stale(void)
{
    u16 k, guard;
    for (k = 0; k < 8; k++) {
        WaitForVBlank();
        do_until();
        push_one(0);
        push_one(0);
        vramQueuePublish();
        if (k & 1) {
            verify();           /* vramQueueFlush, screen off then on */
        } else {
            WaitForVBlank();
            do_until();         /* vramQueueFlushUntil in the blank */
            if (vram_queue_count) do_reclaim();
        }
        while (vramQueueFree() > 8) push_one(0);
        guard = getFrameCount();
        while ((u16)(getFrameCount() - guard) < 3) { }
        if (vram_queue_sent) r_stale_sent++;
    }
    verify();
}

/* vramQueueFlush() after lag frames sent: it starts after them. Eight
 * entries in eight regions, published, sent by lag frames (and poisoned),
 * two more pushed unpublished, then a main flush: one entry sent again
 * leaves POISON in its region, which no later entry covers */
static void phase_resend(void)
{
    u16 k, i, guard;
    for (k = 0; k < 8; k++) {
        verify();               /* the queue empty, VRAM equal to the shadow */
        WaitForVBlank();
        for (i = 0; i < 8; i++) push_one(0);
        vramQueuePublish();
        guard = getFrameCount();
        while ((u16)(getFrameCount() - guard) < 3) { }
        push_one(0);
        push_one(0);
        if (k & 1) {
            verify();           /* vramQueueFlush in force blank */
        } else {
            poll_sent();        /* poisoning takes lines: not in the blank */
            WaitForVBlank();
            do_flush();         /* vramQueueFlush in the blank, screen on */
        }
    }
    verify();
}

/* no gaps, a full queue, tiny entries (cheap to push): most of the time
 * goes to vramQueueFlushUntil() and vramQueueReclaim() moving the queue,
 * and the lag frames land inside them */
static void phase_hammer(void)
{
    u16 start, l0 = r_lags;
    u8 k = 0;
    hammer = 1;
    lag_line = 232;             /* a few entries a lag frame: the rest is moved */
    start = getFrameCount();
    while ((u16)(getFrameCount() - start) < 400) {
        while (vramQueueFree()) push_one(0);
        vramQueuePublish();
        if (k & 1) do_reclaim(); else do_until();
        if ((k & 3) == 0) vramQueuePublish();
        k++;
        if ((k & 63) == 0) verify();
    }
    r_hammer_lags = r_lags - l0;
    verify();
    hammer = 0;
    lag_line = line;
}

static void phase_bandwidth(void)
{
    u16 t;
    forced_size = 1;
    for (t = 0; t < 24; t++) {
        WaitForVBlank();
        do_until();
        while (vramQueueFree()) push_one(0);
        vramQueuePublish();
        delay(1);
        {
            u16 start = getFrameCount();
            while ((u16)(getFrameCount() - start) < 4) { }
        }
        do_reclaim();
    }
    verify();
    forced_size = 0;
}

int main(void)
{
    u16 t, i;

    consoleInit();
    line = isPAL() ? 312 : 262;
    lag_line = line;
    buf_base = (u16)(u32)(const u8 *)&buf[0];
    /* VRAM regions and shadow at 0 */
    REG_VMAIN = 0x80;
    REG_VMADDL = (u8)VBASE;
    REG_VMADDH = (u8)(VBASE >> 8);
    for (i = 0; i < NREG * REG_WORDS; i++) {
        REG_VMDATAL = 0;
        REG_VMDATAH = 0;
        shadow[i] = 0;
    }
    nmiSetLag(on_lag);
    setScreenOn();
    WaitForVBlank();

    for (t = 0; t < TURNS; t++) {
        r_turns = t;
        WaitForVBlank();
        do_until();
        vramQueuePublish();
        step(1 + (rng() & 3));
        do_reclaim();
        while (vramQueueFree() && vramQueueCost() < BUDGET) {
            u16 before = next_serial;
            push_one(BUDGET);
            if (next_serial == before) break;
        }
        if ((t & 15) == 15) verify();
    }
    verify();
    r_turns = t;

    phase_force_blank();
    phase_hand(0);
    phase_hand(1);
    phase_hand(2);
    phase_stale();
    phase_resend();
    phase_hammer();
    phase_bandwidth();

    nmiSetLag(0);
    r_done = 0xC0DE;
    while (1) { }
    return 0;
}
