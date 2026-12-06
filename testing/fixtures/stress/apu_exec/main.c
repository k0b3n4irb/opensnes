/*
 * apuExecute() with an NMI inside its wait (stress fixture, 2026-12-06).
 *
 * clear.spc700.asm writes 0 to its port 0 as its first act: the IPL's echo
 * of the command, which apuExecute() waits for, then lives 22 SPC700 cycles
 * (some 460 master cycles), about seven of its polls. An interrupt that
 * holds the poll loop longer than that across the echo made the loop miss
 * it: it read $00, never the command, and returned 1 after 65 536 polls
 * (about 14 frames), with the program running.
 *
 * Each of the ATTEMPTS rounds: apuReset() (apuWaitBoot() the first time),
 * apuUpload() of the program, WaitForVBlank(), then wait_line_delay()
 * (probe.asm) to scanline LINE0 and k * STEP turns of 36 master cycles
 * (30 from FastROM), then apuExecute(). The command write so walks from
 * line 222 in steps of 72 master cycles (60 from FastROM) over 4.2 lines
 * (3.5), across the NMI of line 225, whose nmiSetLag() callback (busy_cb,
 * probe.asm) holds the CPU some 2 500 master cycles (2 100) and notes
 * whether it took the main thread inside apuExecute's wait: after its
 * command write, before its success path (r_hit[k]; find_wait() locates
 * both in the ROM). r_pc[k] and r_x[k] keep the interrupted PC and X (the
 * poll counter there), r_frames[k] the frames the call took.
 *
 * Read by apu_exec.toml: every round returns 0 (r_fail = 0) and the NMI
 * fell inside the wait in several of them (r_hits: 11 or 12 measured in
 * each build). Before 2026-12-06 10 to 12 rounds per build returned 1, 13
 * (FastROM) to 16 frames each, every one a hit
 * (testing/fixtures/stress/README.md).
 */
#include <snes.h>
#include <snes/apu.h>

extern u8 spc_clear[], spc_clear_end[];

u16 find_wait(void);
void wait_line_delay(u16 line, u16 delay);
void busy_cb(void);

#define SPC_BASE 0x0200
/* two labels of one asm section, not two objects */
/* cppcheck-suppress [comparePointers,subtractPointers] */
#define CLEAR_SIZE ((u16)(spc_clear_end - spc_clear))

#define ATTEMPTS 80
#define LINE0    222
#define STEP     2

u16 wait_lo, wait_hi;   /* apuExecute's wait (find_wait) */
volatile u8 cb_armed;   /* set by main before the call, cleared by busy_cb */
volatile u8 cb_hit;     /* the NMI took apuExecute inside its wait */
volatile u16 cb_x;      /* the interrupted X */
volatile u16 cb_pc;     /* the interrupted PC */

u8 r_ret[ATTEMPTS];     /* apuExecute() of each round                -> 0 */
u8 r_hit[ATTEMPTS];     /* cb_hit of each round */
u16 r_x[ATTEMPTS];      /* cb_x of each round */
u16 r_pc[ATTEMPTS];     /* cb_pc of each round */
u8 r_frames[ATTEMPTS];  /* frames apuExecute() took */

u16 r_find;             /* find_wait(): the wait located             -> 0 */
u16 r_boot;             /* apuWaitBoot()                             -> 0 */
u16 r_size_ok;          /* the last upload echo is not 0             -> 1 */
u16 r_reset_bad;        /* apuReset() that returned 1                -> 0 */
u16 r_upload_bad;       /* apuUpload() that returned 1               -> 0 */
u16 r_fail;             /* apuExecute() that returned 1              -> 0 */
u16 r_hits;             /* rounds whose NMI fell inside the wait     -> several */
u16 r_hit_fail;         /* of those, returned 1                      -> 0 */
u16 r_attempts;         /* rounds run                                -> ATTEMPTS */
u16 r_done;             /* 0xC0DE at the end */

int main(void)
{
    u16 k, f0;
    u8 r;

    consoleInit();
    setScreenOn();

    /* The value port 0 shows before apuExecute() is the last index the IPL
       echoed, (size - 1) & 0xFF; the program writes 0, so they must differ
       for the call to tell "started" from "not yet" (apu.h). */
    r_size_ok = ((CLEAR_SIZE - 1) & 0xFF) != 0;

    r_find = find_wait();
    nmiSetLag(busy_cb);
    r_boot = apuWaitBoot();

    for (k = 0; k < ATTEMPTS; k++) {
        if (k) {
            r_reset_bad += apuReset();
        }
        r_upload_bad += apuUpload(spc_clear, SPC_BASE, CLEAR_SIZE);
        WaitForVBlank();
        cb_hit = 0;
        cb_x = 0x1234;
        cb_pc = 0;
        f0 = getFrameCount();
        cb_armed = 1;
        wait_line_delay(LINE0, k * STEP);
        r = apuExecute(SPC_BASE);
        cb_armed = 0;
        r_frames[k] = (u8)(getFrameCount() - f0);
        r_ret[k] = r;
        r_hit[k] = cb_hit;
        r_x[k] = cb_x;
        r_pc[k] = cb_pc;
        r_fail += r;
        if (cb_hit) {
            r_hits++;
            r_hit_fail += r;
        }
        r_attempts++;
    }
    nmiSetLag(0);

    r_done = 0xC0DE;
    while (1) {
        WaitForVBlank();
    }
    return 0;
}
