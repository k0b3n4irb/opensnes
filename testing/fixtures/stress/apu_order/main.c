/*
 * apu_order: orders to the driver while the apustream module streams.
 *
 * The stock receiver, tickWork 700 (7 000 SPC700 cycles of work a 50 Hz
 * tick: in NTSC its deafness covers the whole vblank window for about one
 * vblank in four), streams res/payload.bin (3 000 bytes to APU RAM $2000)
 * ROUNDS times over, while the program sends NORD orders: one every frame
 * from frame 1 to 40, then bursts of three every ten frames. Order k is
 * (k & 255, $80 | k >> 8, ord_val(k)); the stock receiver adds byte 2 to
 * APU RAM $8000 + k (its stand-in for a driver's work), so each cell holds
 * ord_val(k) when order k was taken once: twice doubles it, never leaves 0.
 *
 * What the manifests read: r_err (receiver and handshake), r_oreq / r_ofull
 * / r_oack (orders requested, refused by a full queue, acknowledged),
 * r_lat[n] (orders taken in the vblank n frames after their request, from
 * the module's own counters: which of its two steps saw the acknowledge),
 * r_latmax, r_fin (frames to the end of the stream), r_pend (orders the
 * module still holds at the end), the stream's bytes and the order cells,
 * r_bank (the WRAM bank the module's state was linked to: $7E by default).
 *
 * The twin fixture ../apu_order7f builds this file with APUSTREAM_BANK := 7F
 * and USER7F: a project buffer of its own in bank $7F (user7f.asm, SLOT 3),
 * filled before the stream and checked after it (r_err bit 8 if the module
 * wrote into it).
 */
#include <snes.h>
#include <snes/apustream.h>
#include "res/payload.inc"

#define ROUNDS 16
#define NORD   58

static const ApuStreamConfig cfg = { 1, 2, 3, 0, 700 };

u16 r_err, r_fin, r_done, r_pend;
u16 r_oreq, r_ofull, r_oack, r_latmax;
u16 r_lat[8];
u16 r_frames, r_bank;
static u16 pushed, want;
static u16 oreqf[NORD];
extern FAR u16 o_done, o_ack1;
static u16 vd0, va0;

#ifdef USER7F
#define USER7F_SIZE 4096
extern FAR u8 user7f[USER7F_SIZE];

static u8 user_val(u16 i)
{
    return (u8)(i * 13 + 7 + (i >> 8));
}
#endif

static u8 ord_val(u16 k)
{
    return (u8)((k * 7 + 0x5A) | 1);
}

static void refill(void)
{
    while (pushed < payload_ENTRIES * ROUNDS && apuStreamFree()) {
        apuStreamPush(&payload_entries[pushed % payload_ENTRIES], 0);
        pushed++;
    }
}

/* each order acknowledged during the vblank part: taken in this vblank
 * (seen by the step at its end) or in the one before (seen at its start) */
static void count_acks(void)
{
    u16 n, first, i, l;
    n = o_done - vd0;
    first = o_ack1 - va0;
    for (i = 0; i < n; i++) {
        l = r_frames - (i < first ? 1 : 0) - oreqf[r_oack];
        if (l > r_latmax)
            r_latmax = l;
        if (l > 7)
            l = 7;
        r_lat[l]++;
        r_oack++;
    }
}

static void request(void)
{
    if (r_frames >= 1 && r_frames <= 40)
        want++;
    else if (r_frames > 40 && r_frames <= 100 && r_frames % 10 == 0)
        want += 3;
    while (want && r_oreq < NORD) {
        if (!apuStreamOrder((u8)r_oreq, (u8)(0x80 | (r_oreq >> 8)), ord_val(r_oreq))) {
            r_ofull++;
            break;
        }
        oreqf[r_oreq] = r_frames;
        r_oreq++;
        want--;
    }
}

int main(void)
{
    u16 i;
    consoleInit();
    setScreenOn();
#ifdef USER7F
    for (i = 0; i < USER7F_SIZE; i++)
        user7f[i] = user_val(i);
#endif
    r_err = apuStreamLoadReceiver();
    if (!r_err)
        r_err = apuStreamInit(&cfg) << 4;
    if (!r_err) {
        refill();
        for (i = 0; i < 400; i++) {
            WaitForVBlank();
            r_frames++;
            vd0 = o_done;
            va0 = o_ack1;
            apuStreamVblank();
            count_acks();
            apuStreamUpdate();
            request();
            refill();
            if (!r_fin && pushed == payload_ENTRIES * ROUNDS && !apuStreamPending())
                r_fin = r_frames;
        }
        r_pend = apuStreamOrders();
        apuStreamStop();
    }
#ifdef USER7F
    for (i = 0; i < USER7F_SIZE; i++)
        if (user7f[i] != user_val(i))
            r_err |= 0x100;
#endif
    r_bank = (u16)((u32)&o_done >> 16);
    r_done = 0xC0DE;
    while (1)
        WaitForVBlank();
    return 0;
}
