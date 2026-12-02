/*
 * The command send path when the driver never acknowledges: the bounded
 * wait, the refusal, and the port lock under the queue drain (stress
 * fixture, 2026-12-02).
 *
 * Every command waits, bounded, for the acknowledgement of the previous one
 * before it writes the ports, and holds the port lock while it does, so that
 * audioQueueDrain() run from an nmiSetLag() callback sends nothing over it.
 * This ROM checks, on luna:
 *   1. COST_SENDS master-volume commands, each with the previous one long
 *      acknowledged, all AUDIO_OK (frames 40 to about 110: the window
 *      `luna profile --from-frame 40 --until-frame 110` reads for the cost
 *      of one send);
 *   2. a pending command the driver will never acknowledge (sequence bits 0,
 *      which no command carries): audioSetVolume() returns
 *      AUDIO_ERR_TIMEOUT, counts one refusal (audio_error_count + 1,
 *      audio_error_last AUDIO_ERR_TIMEOUT), forgets the command, leaves the
 *      lock at 0 and the mirrored volume unchanged;
 *   3. the wait gave up no sooner than the C loop it replaced did (the main
 *      thread does not wait for VBlank meanwhile: every NMI is a lag frame,
 *      and the frames counted are wall time);
 *   4. the lock: the callback ran during that wait, found the lock set on
 *      each run, and its queued order stayed queued; once the wait is over
 *      the order is sent and the next command is AUDIO_OK.
 * Read by audio_timeout.toml.
 */
#include <snes.h>
#include <snes/audio.h>

#define COST_SENDS      32u
#define NEVER_ACKED     0x3F    /* sequence bits 0: never sent, never echoed */

extern u8 audio_port_lock;      /* audio.c */
extern u8 audio_pending;

u16 r_cost_bad;                 /* sends of phase 1 not AUDIO_OK         -> 0 */
u16 r_rc;                       /* the refused send                     -> 4 */
u16 r_errs;                     /* audio_error_count moved by it        -> 1 */
u16 r_last;                     /* audio_error_last                     -> 4 */
u16 r_pending_after;            /* audio_pending after the refusal      -> 0 */
u16 r_lock_after;               /* audio_port_lock after the refusal    -> 0 */
u16 r_vol_kept;                 /* audioGetVolume() unchanged           -> 1 */
u16 r_wait_frames;              /* frames the refused send lasted */
u16 r_runs_during;              /* callback runs during the wait        -> >= 1 */
u16 r_unlocked_during;          /* of those, runs that found no lock    -> 0 */
u16 r_sent_during;              /* orders the callback sent meanwhile   -> 0 */
u16 r_left;                     /* orders left queued at the end        -> 0 */
u16 r_next_rc;                  /* the send after it all                -> 0 */
u16 r_errs_total;               /* audio_error_count moved overall      -> 1 */
u16 r_done;

static u8 in_wait;

static void lag_tick(void)
{
    u8 before, after;

    if (!in_wait) {
        audioQueueDrain(1);
        return;
    }
    r_runs_during++;
    if (!audio_port_lock) {
        r_unlocked_during++;
    }
    before = audioQueueCount();
    after = audioQueueDrain(1);
    r_sent_during += (u8)(before - after);
}

int main(void)
{
    u16 i, f0, err0;

    consoleInit();
    setScreenOn();
    audioInit();

    /* 1. the cost window: one send every other frame, the previous one acknowledged */
    while (getFrameCount() < 40) {
    }
    for (i = 0; i < COST_SENDS; i++) {
        WaitForVBlank();
        if (audioSetVolume(AUDIO_VOL_MAX) != AUDIO_OK) {
            r_cost_bad++;
        }
        WaitForVBlank();
    }
    while (getFrameCount() < 120) {
    }

    /* 2-4. a command that is never acknowledged */
    err0 = audio_error_count;
    audioQueueSetVolume(AUDIO_VOL_MAX);
    WaitForVBlank();
    nmiSetLag(lag_tick);
    audio_pending = NEVER_ACKED;
    in_wait = 1;
    f0 = getFrameCount();
    r_rc = audioSetVolume(64);
    r_wait_frames = getFrameCount() - f0;
    in_wait = 0;
    r_errs = audio_error_count - err0;
    r_last = audio_error_last;
    r_pending_after = audio_pending;
    r_lock_after = audio_port_lock;
    r_vol_kept = (audioGetVolume() == AUDIO_VOL_MAX);

    f0 = getFrameCount();
    while (audioQueueCount() && (u16)(getFrameCount() - f0) < 30) {
    }
    nmiSetLag(0);
    r_left = audioQueueCount();
    WaitForVBlank();
    r_next_rc = audioSetVolume(AUDIO_VOL_MAX);
    r_errs_total = audio_error_count - err0;

    r_done = 0xC0DE;
    while (1) {
        WaitForVBlank();
    }
    return 0;
}
