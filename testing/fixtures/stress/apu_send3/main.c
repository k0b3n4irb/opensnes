/*
 * apuSend3(): three bytes an exchange to a program of one's own on the
 * SPC700 (stress fixture, 2026-12-05).
 *
 * recv.spc700.asm takes each case as a header of two exchanges (sent by
 * apuSend3() itself) and then the data; it stores the bytes at the address
 * the header names and the index of each exchange 0x400 bytes further on,
 * where apu_send3.toml reads them back from APU RAM. The cases:
 *   1  one exchange (mask 0xFF)
 *   2  ten exchanges from index 0xFA: the index wraps through 0xFF to 0x03
 *   3  mask 0x03, nine exchanges from 2 (2 3 0 1 2 3 0 1 2)
 *   4  mask 0x01, six from 1 (1 0 1 0 1 0)
 *   5  mask 0x0F from 0x8E: the first index is not masked (8E 0F 00 01 02)
 *   6  300 exchanges, 900 bytes from a ROM bank other than $00, mask 0xFF:
 *      every index twice over, the source offset past 256 and 512
 *   7  ten exchanges from FAR RAM (bank $7E, above $2000)
 *   8  count 0 between a header and the data: returns 0 and sends nothing
 *      (anything it wrote on port 0 would be taken as the first exchange)
 *   9  the driver answers the LAST exchange with 0xE7: done = 0xE7, 0
 *  10  the same with done = APU_NO_DONE: 1 (0xE7 is not its index)
 *  11  the driver answers the FIRST of three exchanges with 0xE7, done 0xE7:
 *      1 (done counts for the last exchange only)
 *  12  the driver answers two exchanges of five, then never: 1
 *  13  from an nmiSetLag() callback (the only sender then), while the main
 *      thread fills its own compiler scratch (tcc__r1..r3h) with a pattern
 *      and checks it (guard.asm): header and six exchanges, 0; the main
 *      thread's scratch untouched
 *  14  21 BRR blocks (63 exchanges) to the bench loop of the receiver, the
 *      shape the tutorial recommends
 *  15  63 exchanges to a receiver that reads port 3 first, as soon as the
 *      index shows (the bytes must be on the ports before the index)
 *
 * make BENCH=1: a ROM that only repeats case 14, by apuSend3() and by the
 * C loop send3_c() below, for `luna profile` (docs/tutorials/audio_samples.md
 * gives the commands and the figures).
 */
#include <snes.h>
#include <snes/apu.h>

extern u8 spc_recv[], spc_recv_end[];
extern u8 pat900[];         /* 900 bytes, ROM bank 1 and up (data.asm) */
extern u8 bench189[];       /* 189 bytes: 21 BRR-sized blocks */

#define SPC_BASE 0x0200
/* cppcheck-suppress [comparePointers,subtractPointers] */
#define RECV_SIZE ((u16)(spc_recv_end - spc_recv))

#define M_ECHO       0
#define M_DONE_LAST  1
#define M_DONE_FIRST 2
#define M_STOP       3
#define M_BENCH      4
#define M_EAGER      5
#define DONE_VAL     0xE7

u8 hdr[6];
u8 hk = 0xC0;               /* index of the next header (0xC0, 0xC2, ...) */

#ifndef BENCH
/* Sends the header of a case: two exchanges, indices hk and hk + 1. */
static u16 send_header(u16 dst, u8 mode, u16 count, u8 param)
{
    u16 r;
    hdr[0] = (u8)dst;
    hdr[1] = (u8)(dst >> 8);
    hdr[2] = mode;
    hdr[3] = (u8)count;
    hdr[4] = (u8)(count >> 8);
    hdr[5] = param;
    r = apuSend3(hdr, 2, hk, 0xFF, APU_NO_DONE);
    hk += 2;
    return r;
}
#endif

#ifdef BENCH
/* The straightforward C loop, for the measure (unbounded waits). */
static u8 send3_c(const u8 *src, u16 count, u8 k, u8 mask)
{
    while (count) {
        REG_APUIO1 = src[0];
        REG_APUIO2 = src[1];
        REG_APUIO3 = src[2];
        REG_APUIO0 = k;
        while (REG_APUIO0 != k) {
        }
        k = (k + 1) & mask;
        src += 3;
        count--;
    }
    return 0;
}

/* The same, for the headers only: its own labels in the profile. */
static void header_c(const u8 *src)
{
    u8 k = 0xC0;
    u16 count = 2;
    while (count) {
        REG_APUIO1 = src[0];
        REG_APUIO2 = src[1];
        REG_APUIO3 = src[2];
        REG_APUIO0 = k;
        while (REG_APUIO0 != k) {
        }
        k++;
        src += 3;
        count--;
    }
}
#endif

u16 r_boot;             /* IPL, upload, execute, ready byte  -> 0 */
u16 r_hdr;              /* OR of every header's return        -> 0 */
u16 r_c[16];            /* r_c[n]: case n's return            */
u16 r_f[16];            /* r_f[n]: frames case n took         */
u16 r_main_bad;         /* case 13: main scratch words changed -> 0 */
u16 dpg_rounds;         /* case 13: checks made meanwhile      -> > 0 */
extern u16 dp_guard(void);
u16 r_done;             /* 0xC0DE at the end */

FAR u8 far_src[30];

const u8 ram_like[3] = { 0x11, 0x22, 0x33 };

volatile u8 cb_armed;
volatile u8 cb_finished;
u8 nmi_src[18];

#ifndef BENCH
static void lag_cb(void)
{
    if (!cb_armed) {
        return;
    }
    cb_armed = 0;
    r_hdr |= send_header(0x6000, M_ECHO, 6, 0);
    r_c[13] = apuSend3(nmi_src, 6, 0x30, 0xFF, APU_NO_DONE);
    cb_finished = 1;
}
#endif

static u16 boot_receiver(void)
{
    u16 r, n;
    r = apuWaitBoot();
    r |= apuUpload(spc_recv, SPC_BASE, RECV_SIZE);
    r |= apuExecute(SPC_BASE);
    n = 0;
    while (REG_APUIO0 != 0xA5) {
        if (++n == 0) {
            return r | 2;
        }
    }
    return r;
}

#ifdef BENCH
int main(void)
{
    u16 i;
    consoleInit();
    setScreenOn();
    r_boot = boot_receiver();
    /* The headers go by send3_c() (an inlined copy of its own), so that
       apuSend3's labels count the bench exchanges alone. Port 0 reads
       0x3E after a bench (its last index), 0xC1 after a header: each first
       index differs from what the port shows. */
    hdr[0] = 0x00;
    hdr[1] = 0xE0;
    hdr[2] = M_BENCH;
    hdr[3] = 21;
    hdr[4] = 0;
    hdr[5] = 0;
    for (i = 0; i < 50; i++) {
        header_c(hdr);
        r_c[1] |= apuSend3(bench189, 63, 0, 0xFF, APU_NO_DONE);
        header_c(hdr);
        r_c[2] |= send3_c(bench189, 63, 0, 0xFF);
    }
    r_done = 0xC0DE;
    while (1) {
        WaitForVBlank();
    }
    return 0;
}
#else

#define CASE(n, call) do { u16 f0_ = getFrameCount(); r_c[n] = (call); \
                           r_f[n] = getFrameCount() - f0_; } while (0)

int main(void)
{
    u16 i;

    consoleInit();
    setScreenOn();

    for (i = 0; i < 30; i++) {
        far_src[i] = (u8)(0xA0 + i);
    }
    for (i = 0; i < 18; i++) {
        nmi_src[i] = (u8)(0x50 + i * 3);
    }

    r_boot = boot_receiver();

    r_hdr |= send_header(0x1000, M_ECHO, 1, 0);
    CASE(1, apuSend3(ram_like, 1, 0x10, 0xFF, APU_NO_DONE));

    r_hdr |= send_header(0x1800, M_ECHO, 10, 0);
    CASE(2, apuSend3(pat900, 10, 0xFA, 0xFF, APU_NO_DONE));

    r_hdr |= send_header(0x2000, M_ECHO, 9, 0);
    CASE(3, apuSend3(pat900 + 30, 9, 2, 0x03, APU_NO_DONE));

    r_hdr |= send_header(0x2800, M_ECHO, 6, 0);
    CASE(4, apuSend3(pat900 + 60, 6, 1, 0x01, APU_NO_DONE));

    r_hdr |= send_header(0x3000, M_ECHO, 5, 0);
    CASE(5, apuSend3(pat900 + 90, 5, 0x8E, 0x0F, APU_NO_DONE));

    r_hdr |= send_header(0x3800, M_ECHO, 300, 0);
    CASE(6, apuSend3(pat900, 300, 0x00, 0xFF, APU_NO_DONE));

    r_hdr |= send_header(0x4000, M_ECHO, 10, 0);
    CASE(7, apuSend3(far_src, 10, 0x40, 0xFF, APU_NO_DONE));

    r_hdr |= send_header(0x4800, M_ECHO, 2, 0);
    CASE(8, apuSend3(pat900 + 120, 0, 0x55, 0xFF, 0x55));
    r_c[8] |= apuSend3(pat900 + 120, 2, 0x60, 0xFF, APU_NO_DONE) << 1;

    r_hdr |= send_header(0x5000, M_DONE_LAST, 4, DONE_VAL);
    CASE(9, apuSend3(pat900 + 150, 4, 0x70, 0xFF, DONE_VAL));

    r_hdr |= send_header(0x5100, M_DONE_LAST, 4, DONE_VAL);
    CASE(10, apuSend3(pat900 + 150, 4, 0x78, 0xFF, APU_NO_DONE));

    r_hdr |= send_header(0x5200, M_DONE_FIRST, 3, DONE_VAL);
    CASE(11, apuSend3(pat900 + 180, 3, 0x80, 0xFF, DONE_VAL));

    r_hdr |= send_header(0x5800, M_STOP, 5, 2);
    CASE(12, apuSend3(pat900 + 210, 5, 0x90, 0xFF, APU_NO_DONE));

    /* 13: the lag callback sends while dp_guard() watches the main
       thread's scratch (it returns once the callback has finished) */
    {
        u16 f0 = getFrameCount();
        cb_armed = 1;
        nmiSetLag(lag_cb);
        r_main_bad = dp_guard();
        nmiSetLag(0);
        r_f[13] = getFrameCount() - f0;
    }

    r_hdr |= send_header(0xE000, M_BENCH, 21, 0);
    CASE(14, apuSend3(bench189, 63, 0x00, 0xFF, APU_NO_DONE));

    r_hdr |= send_header(0x7000, M_EAGER, 63, 0x40);
    CASE(15, apuSend3(bench189, 63, 0x40, 0xFF, APU_NO_DONE));

    r_done = 0xC0DE;
    while (1) {
        WaitForVBlank();
    }
    return 0;
}
#endif
