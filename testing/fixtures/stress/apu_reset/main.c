/*
 * apuReset(): the swap that ends a program without a click, and the
 * waits that end when the APU never answers (stress fixture, 2026-12-02).
 *
 * tone.spc700.asm plays a sine through a running echo and polls for the
 * reset request with APU_CHECK_RESET; dead.spc700.asm never polls. This ROM:
 *   1. boots the IPL, uploads and starts the tone, lets it play 90 frames;
 *   2. apuReset(): 0, within two frames (the macro's release and echo fade
 *      take 12.5 to 17.5 ms);
 *   3. uploads the tone again and starts it (0, 0): the IPL is really back;
 *      60 frames later, apuReset() again (0);
 *   4. uploads and starts the dead program, then apuReset(): 1, after the
 *      whole bound (8 x 65 536 polls, at least 1.6 s: 96 frames and more);
 *   5. on the APU left in that state (no IPL: the dead loop runs), every
 *      call returns 1 instead of hanging: apuWaitBoot(), apuUpload(),
 *      apuExecute(), each in a few frames.
 * Read by apu_reset.toml (the values) and by testing/audio_faults.py (the
 * sound of steps 1 to 3: no gap, no click, no voice cut).
 *
 * Before 2026-12-02 the library hung for ever at step 4 (r_done never
 * written), and the macro muted the DSP 10 SPC700 cycles after its key-off:
 * luna audio-check found a click at each swap (testing/fixtures/stress/README.md
 * quotes both runs).
 */
#include <snes.h>
#include <snes/apu.h>

extern u8 spc_tone[], spc_tone_end[];
extern u8 spc_dead[], spc_dead_end[];

#define SPC_BASE 0x0200

/* two labels of one asm section, not two objects */
/* cppcheck-suppress [comparePointers,subtractPointers] */
#define TONE_SIZE ((u16)(spc_tone_end - spc_tone))
/* cppcheck-suppress [comparePointers,subtractPointers] */
#define DEAD_SIZE ((u16)(spc_dead_end - spc_dead))

u16 r_boot;             /* apuWaitBoot() at power-on                 -> 0 */
u16 r_start1;           /* apuUpload() + apuExecute() of the tone, OR -> 0 */
u16 r_reset1;           /* apuReset() of the tone                    -> 0 */
u16 r_reset1_frames;    /* frames it took                            -> 0..2 */
u16 r_start2;           /* the tone again after the reset            -> 0 */
u16 r_reset2;           /* and its reset                             -> 0 */
u16 r_start_dead;       /* upload + execute of the dead program      -> 0 */
u16 r_reset_dead;       /* apuReset() of a program that never polls  -> 1 */
u16 r_reset_dead_frames;/* frames the bound took                     -> >= 96 */
u16 r_boot_dead;        /* apuWaitBoot() with no IPL running         -> 1 */
u16 r_boot_dead_frames;
u16 r_upload_dead;      /* apuUpload() with no IPL running           -> 1 */
u16 r_upload_dead_frames;
u16 r_execute_dead;     /* apuExecute() with no IPL running          -> 1 */
u16 r_execute_dead_frames;
u16 r_done;             /* 0xC0DE at the end */

static void wait_frames(u16 n)
{
    while (n--) {
        WaitForVBlank();
    }
}

static u16 start_program(const u8 *image, u16 size)
{
    u16 r = apuUpload(image, SPC_BASE, size);
    r |= apuExecute(SPC_BASE);
    return r;
}

int main(void)
{
    u16 f0;

    consoleInit();
    setScreenOn();

    r_boot = apuWaitBoot();
    r_start1 = start_program(spc_tone, TONE_SIZE);
    wait_frames(90);

    f0 = getFrameCount();
    r_reset1 = apuReset();
    r_reset1_frames = getFrameCount() - f0;

    r_start2 = start_program(spc_tone, TONE_SIZE);
    wait_frames(60);
    r_reset2 = apuReset();

    r_start_dead = start_program(spc_dead, DEAD_SIZE);
    f0 = getFrameCount();
    r_reset_dead = apuReset();
    r_reset_dead_frames = getFrameCount() - f0;

    f0 = getFrameCount();
    r_boot_dead = apuWaitBoot();
    r_boot_dead_frames = getFrameCount() - f0;
    f0 = getFrameCount();
    r_upload_dead = apuUpload(spc_tone, SPC_BASE, TONE_SIZE);
    r_upload_dead_frames = getFrameCount() - f0;
    f0 = getFrameCount();
    r_execute_dead = apuExecute(SPC_BASE);
    r_execute_dead_frames = getFrameCount() - f0;

    r_done = 0xC0DE;
    while (1) {
        WaitForVBlank();
    }
    return 0;
}
