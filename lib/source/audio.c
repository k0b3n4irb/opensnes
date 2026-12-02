/**
 * @file audio.c
 * @brief OpenSNES Audio System v2 — C command layer over the resident
 *        SPC700 driver (audio_driver.spc700.asm)
 *
 * Replaces the legacy PVSnesLib-ABI audio.asm (retired 2026-07 — it
 * had zero callers and its multi-arg functions read garbage under
 * cc65816).
 * Pure C: the cc65816 ABI comes for free and the ABI lint has nothing
 * to verify. None of these calls sit on a per-frame hot path.
 *
 * Protocol: one command at
 * a time over $2140-$2143. Command byte = (seq << 6) | opcode with seq
 * cycling 1..3, so consecutive commands always differ and the driver's
 * echo-ack is unambiguous. $FE is never sent: it is APU_RESET_MAGIC,
 * so apuReset() hot-swap works over the driver. Every wait is bounded
 * — the audio API returns AUDIO_ERR_TIMEOUT instead of hanging.
 *
 * One sender at a time. An nmiSetLag() callback may be that sender (the
 * ports are written by long address, the state is in WRAM below $2000:
 * the callback's data bank $7E changes nothing); the list of what is safe
 * there is in audio.h, and testing/fixtures/stress/audio_nmi runs it.
 */

#include <snes/audio.h>
#include <snes/apu.h>

/* APU I/O ports. Reading returns the SPC700's output latch; writing
 * sets its input latch — same address, different registers. volatile
 * is honoured by QBE (chantier A2). */
#define APU_IO0 (*(volatile u8 *)0x2140)
#define APU_IO1 (*(volatile u8 *)0x2141)
#define APU_IO2 (*(volatile u8 *)0x2142)
#define APU_IO3 (*(volatile u8 *)0x2143)

/* Driver opcodes (must match audio_driver.spc700.asm's cmd_table) */
#define OP_MVOL      0x01
#define OP_KON       0x02
#define OP_KOFF      0x03
#define OP_VVOL      0x04
#define OP_VPITCH    0x05
#define OP_VADSR     0x06
#define OP_VGAIN     0x07
#define OP_ECHO_CFG  0x08
#define OP_ECHO_FIR  0x09   /* p0 = tap 0-7; 8 = EFB extension */
#define OP_ECHO_ON   0x0A
#define OP_DIR_SET   0x0B
#define OP_LOAD      0x0C
#define OP_ENVX      0x0D
#define OP_PING      0x0E
#define OP_LOAD_SIZE 0x0F
#define OP_VSET      0x10   /* volume and pitch of a voice, one handshake; split by the voice's pan */
#define OP_VPAN      0x11   /* the pan weight VSET splits a voice's volume with */
#define OP_LOAD_BASE 0x12   /* p1 = the address DIR_SET builds the next entry from (a sample sent in several LOADs) */

/* ARAM sample area (spec: driver $0200-$09FF, directory $0A00,
 * samples from $0B00 up to the echo ring, or to the IPL when there is
 * none) */
#define SAMPLE_BASE 0x0B00
#define SAMPLE_CEIL_FULL 0xFFC0   /* under the IPL ROM's 64 bytes */
/* The echo ring ends here and starts delay x 2 KB below: it takes what its
 * delay needs and no more (until 2026-10-13 it started at $C000 whatever
 * the delay, 16 KB off the sample area for a 4 KB ring). ESA is a page
 * number, so the ring ends on a page; the page above ($FF00) holds the IPL
 * at $FFC0, and a ring that passed $FFFF would go on at $0000 (anomie's
 * S-DSP doc: "The echo buffer will wrap within 16 bits"). The driver
 * derives ESA the same way: $FF - 8 x delay. */
#define ECHO_RING_END 0xFF00

/* Default one-shot envelope for a voice whose ADSR/GAIN the user never
 * configured: instant attack, no decay, full sustain — KOFF releases. */
#define DEFAULT_ADSR1 0x8F
#define DEFAULT_ADSR2 0xE0

#define DRIVER_VERSION 2
#define SPC_DRIVER_BASE 0x0200

/* Bounded-wait iterations for one ack (~2 frames of slow-ROM loop). */
#define ACK_SPIN_MAX 20000

/*============================================================================
 * Module state (WRAM mirror — the driver is write-mostly; reads that
 * don't need the DSP are answered from here without an APU round-trip)
 *============================================================================*/

extern u8 audio_driver_blob[], audio_driver_blob_end[];

static u8 audio_ready;          /* PING succeeded after upload */
u8 audio_seq;                   /* command sequence bits, cycles 1..3 (shared with audio_vset.asm) */
static u8 audio_mvol;           /* mirrored master volume */

typedef struct {
    u8 sample_id;
    u8 volume;
    u8 pan;
    u8 env_set;         /* user called SetADSR/SetGain for this voice */
    u16 pitch;
    u16 vol_lr;         /* the VVOL parameter last sent: right << 8 | left */
    u8 sent;            /* what the driver already holds for this voice: SENT_* */
    u8 pan_drv;         /* the pan the driver's VSET holds for this voice (centre at boot) */
} VoiceMirror;

#define SENT_VOL   0x01     /* vol_lr was sent */
#define SENT_PITCH 0x02     /* pitch was sent */
#define SENT_ENV   0x04     /* the default envelope was sent */

/* Shared with audio_vset.asm, which indexes it by voice * 10 and knows the
 * offsets of volume, pan, pitch, vol_lr, sent and pan_drv: a change of this
 * struct is a change of that file. */
VoiceMirror audio_voice_mirror[AUDIO_MAX_VOICES];
_Static_assert(sizeof(VoiceMirror) == 10, "audio_vset.asm indexes the mirror by voice * 10");

/* Sample directory mirror + bump allocator (CPU side owns allocation;
 * the driver only writes the ARAM directory entries it is told to).
 * FAR: 512 bytes reached only by name, kept out of the 8 KB plain band. */
static FAR AudioSample sample_mirror[AUDIO_MAX_SAMPLES];
static u16 sample_next_free;
/* Where the sample area ends: at the echo ring once the game has
 * configured an echo, at the top of RAM as long as it has not (the DSP
 * writes nothing there while FLG bit 5 is set — fullsnes, "6Ch - FLG":
 * "Echo Buffer Writes (0=Enable, 1=Disable)" — and the driver sets it at
 * start and keeps it until ECHO_CFG). */
static u16 sample_ceil;

/* The sample being loaded in steps (audioLoadSampleBegin / Step). */
static u8 step_id = 0xFF;       /* 0xFF: none */
static const u8 *step_src;      /* what is left to send */
static u16 step_left;
static u16 step_dst;            /* where the next byte goes */
static u16 step_loop;
static u8 audio_rr_voice;   /* round-robin auto-allocation cursor */

/* The CPU side of the upload stream (audio_stream.asm) */
extern u16 audio_stream_blocks(const u8 *data, u16 full, u16 tail);

/*============================================================================
 * Command primitive
 *============================================================================*/

/* Every refusal goes through here, so that a caller who drops the return
 * code still leaves a trace a test (or a debugger) can read. */
u16 audio_error_count;          /**< refusals since power-on (wraps at 65536) */
u8 audio_error_last;            /**< the code of the latest one (AUDIO_ERR_*) */

extern void audioRefusedTrip(void);   /* audio_vset.asm: WDM $01 */

static u8 audio_refuse(u8 code) {
    audioRefusedTrip();
    audio_error_count++;
    audio_error_last = code;
    return code;
}

/* The command the driver has not acknowledged yet (0: none). */
u8 audio_pending;               /* shared with audio_vset.asm */

/* The lock of the ports $2140-$2143: non-zero while a command is being
 * written, or a sample block streamed, from this context. audioQueueDrain()
 * runs from an interrupt (an nmiSetLag callback) and sends nothing while it
 * is set: the interrupted code would find its ports rewritten. Shared with
 * audio_vset.asm. */
u8 audio_port_lock;

/**
 * @brief Wait (bounded) for the driver to acknowledge the pending command.
 * @return AUDIO_OK (also when nothing is pending) or AUDIO_ERR_TIMEOUT
 */
static u8 cmd_wait(void) {
    u16 spin;
    u8 cmd = audio_pending;

    if (!cmd) {
        return AUDIO_OK;
    }
    audio_pending = 0;
    for (spin = 0; spin < ACK_SPIN_MAX; spin++) {
        if (APU_IO0 == cmd) {
            return AUDIO_OK;
        }
    }
    return AUDIO_ERR_TIMEOUT;   /* not counted here: audioSetEcho() retries this wait */
}

/**
 * @brief Send one command and return at once; the ack is awaited by the
 *        NEXT command, before it writes the ports.
 *
 * A command used to wait for its own ack, nearly all of it the driver's
 * turn — and a voice in vibrato sends one a frame (2026-10-10). The ports must not change until
 * the driver has taken the command, so the wait is not removed, it is
 * moved to where it is needed: a command sent alone costs the port writes,
 * commands sent in a burst wait for one another as before.
 *
 * @return AUDIO_OK, or AUDIO_ERR_TIMEOUT when the PREVIOUS command was
 *         never acknowledged (nothing is sent then)
 */
static u8 cmd_post(u8 op, u8 p0, u16 p1) {
    u8 cmd;

    audio_port_lock++;
    if (cmd_wait() != AUDIO_OK) {
        audio_port_lock--;
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }
    audio_seq = (u8)(audio_seq >= 3 ? 1 : audio_seq + 1);
    cmd = (u8)((audio_seq << 6) | op);

    APU_IO1 = p0;
    APU_IO2 = (u8)p1;
    APU_IO3 = (u8)(p1 >> 8);
    APU_IO0 = cmd;
    audio_pending = cmd;
    audio_port_lock--;
    return AUDIO_OK;
}

/**
 * @brief Send one command and wait (bounded) for its ack: for a command
 *        whose result is read back, or that the ports must be free after
 *        (the sample stream).
 * @return AUDIO_OK or AUDIO_ERR_TIMEOUT
 */
static u8 cmd_send(u8 op, u8 p0, u16 p1) {
    if (cmd_post(op, p0, p1) != AUDIO_OK) {
        return AUDIO_ERR_TIMEOUT;   /* cmd_post counted it */
    }
    if (cmd_wait() != AUDIO_OK) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }
    return AUDIO_OK;
}

/*============================================================================
 * Initialization
 *============================================================================*/

u8 audioInit(void) {
    u8 i;

    audio_ready = 0;
    audio_pending = 0;
    audio_seq = 0;
    audio_mvol = AUDIO_VOL_MAX;
    audio_rr_voice = 0;
    sample_next_free = SAMPLE_BASE;
    sample_ceil = SAMPLE_CEIL_FULL;
    step_id = 0xFF;
    for (i = 0; i < AUDIO_MAX_VOICES; i++) {
        audio_voice_mirror[i].sample_id = 0xFF;
        audio_voice_mirror[i].volume = AUDIO_VOL_MAX;
        audio_voice_mirror[i].pan = AUDIO_PAN_CENTER;
        audio_voice_mirror[i].pan_drv = AUDIO_PAN_CENTER;
        audio_voice_mirror[i].env_set = 0;
        audio_voice_mirror[i].pitch = AUDIO_PITCH_DEFAULT;
        audio_voice_mirror[i].vol_lr = 0;
        audio_voice_mirror[i].sent = 0;       /* the new driver was given nothing yet */
    }
    for (i = 0; i < AUDIO_MAX_SAMPLES; i++) {
        sample_mirror[i].flags = 0;
    }

    if (apuWaitBoot() != 0) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);   /* the IPL is not running: nothing to upload to */
    }
    if (apuUpload(audio_driver_blob, SPC_DRIVER_BASE,
                  /* two labels of one asm section, not two objects */
                  /* cppcheck-suppress [comparePointers,subtractPointers] */
                  (u16)(audio_driver_blob_end - audio_driver_blob)) != 0 ||
        apuExecute(SPC_DRIVER_BASE) != 0) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);   /* the IPL stopped answering */
    }

    /* Handshake: the driver answers PING with its version on result0 */
    if (cmd_send(OP_PING, 0, 0) == AUDIO_OK && APU_IO1 == DRIVER_VERSION) {
        audio_ready = 1;
        return AUDIO_OK;
    }
    return audio_refuse(AUDIO_ERR_TIMEOUT);
}

u8 audioIsReady(void) {
    return audio_ready;
}

/* cmd_wait() without the loop: one look at the ack port. No refusal is
 * counted and nothing is written to the ports: a 0 is not an error, the
 * caller asks again later. */
u8 audioCommandDone(void) {
    u8 cmd = audio_pending;

    if (!cmd) {
        return 1;
    }
    if (APU_IO0 != cmd) {
        return 0;
    }
    audio_pending = 0;
    return 1;
}

/*============================================================================
 * Command queue (RAM ring drained without waiting)
 *============================================================================*/

/* A game loop slower than the music posts its orders late; a queue lets the
 * loop say what to do and an nmiSetLag() callback (one sender) send it at the
 * pace of the driver. One producer (main thread) and one consumer (the
 * drain): the producer writes the entry, then moves the head; the consumer
 * reads the entry, then moves the tail. */
#define AQ_SIZE 16u             /* entries; a power of two */

typedef struct { u8 op; u8 p0; u16 p1; } QueuedCmd;

static QueuedCmd aq_ring[AQ_SIZE];
static u8 aq_head;              /* next free entry (producer) */
static u8 aq_tail;              /* next entry to send (consumer) */

static u8 aq_push(u8 op, u8 p0, u16 p1) {
    u8 h = aq_head;

    if ((u8)(h - aq_tail) >= AQ_SIZE) {
        return audio_refuse(AUDIO_ERR_NO_MEMORY);
    }
    aq_ring[h & (AQ_SIZE - 1)].op = op;
    aq_ring[h & (AQ_SIZE - 1)].p0 = p0;
    aq_ring[h & (AQ_SIZE - 1)].p1 = p1;
    aq_head = (u8)(h + 1);
    return AUDIO_OK;
}

u8 audioQueueStopVoices(u8 mask) {
    if (!mask) {
        return AUDIO_OK;
    }
    return aq_push(OP_KOFF, mask, 0);
}

u8 audioQueueSetVolume(u8 volume) {
    if (volume > AUDIO_VOL_MAX) {
        volume = AUDIO_VOL_MAX;
    }
    return aq_push(OP_MVOL, volume, 0);
}

u8 audioQueueSetVoicePitch(u8 voice, u16 pitch) {
    if (voice >= AUDIO_MAX_VOICES) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    if (pitch > 0x3FFF) {
        pitch = 0x3FFF;
    }
    return aq_push(OP_VPITCH, voice, pitch);
}

u8 audioQueueCount(void) {
    return (u8)(aq_head - aq_tail);
}

u8 audioQueueDrain(u8 maxCmds) {
    QueuedCmd *e;

    while (maxCmds && aq_tail != aq_head) {
        if (audio_port_lock || !audioCommandDone()) {
            break;              /* ports in use by the interrupted code, or driver busy */
        }
        e = &aq_ring[aq_tail & (AQ_SIZE - 1)];
        if (cmd_post(e->op, e->p0, e->p1) != AUDIO_OK) {
            break;              /* counted by cmd_post; the entry stays */
        }
        aq_tail = (u8)(aq_tail + 1);
        maxCmds--;
    }
    return (u8)(aq_head - aq_tail);
}

/*============================================================================
 * Master volume
 *============================================================================*/

u8 audioSetVolume(u8 volume) {
    u8 err;
    if (volume > AUDIO_VOL_MAX) {
        volume = AUDIO_VOL_MAX;
    }
    err = cmd_post(OP_MVOL, volume, 0);
    if (err == AUDIO_OK) {
        audio_mvol = volume;
    }
    return err;
}

u8 audioGetVolume(void) {
    return audio_mvol;
}

/*============================================================================
 * Voice control
 *============================================================================*/

u8 audioStopVoices(u8 mask) {
    if (!mask) {
        return AUDIO_OK;        /* nothing to stop: no command, no handshake */
    }
    /* The driver's KOFF takes a mask: one command for any set of voices. */
    return cmd_post(OP_KOFF, mask, 0);
}

u8 audioStopVoice(u8 voice) {
    if (voice >= AUDIO_MAX_VOICES) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    return audioStopVoices((u8)(1 << voice));
}

u8 audioStopAll(void) {
    return audioStopVoices(0xFF);
}

u8 audioSetVoiceVolume(u8 voice, u8 volumeL, u8 volumeR) {
    u8 err;
    if (voice >= AUDIO_MAX_VOICES) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    /* VxVOLL / VxVOLR are signed: a value of 128 or more is a negative
     * volume, which inverts the phase (anomie-sdsp). Clamp to the 0-127 the
     * header promises (until 2026-10-03 the byte went through as given). */
    if (volumeL > 127) volumeL = 127;
    if (volumeR > 127) volumeR = 127;
    err = cmd_post(OP_VVOL, voice, (u16)((u16)volumeR << 8 | volumeL));
    if (err == AUDIO_OK) {
        /* mirror keeps the max of both for state reporting */
        audio_voice_mirror[voice].volume = volumeL > volumeR ? volumeL : volumeR;
        audio_voice_mirror[voice].vol_lr = (u16)((u16)volumeR << 8 | volumeL);
        audio_voice_mirror[voice].sent |= SENT_VOL;
    }
    return err;
}

u8 audioSetVoicePitch(u8 voice, u16 pitch) {
    u8 err;
    if (voice >= AUDIO_MAX_VOICES) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    if (pitch > 0x3FFF) {
        pitch = 0x3FFF;        /* DSP pitch is 14-bit */
    }
    err = cmd_post(OP_VPITCH, voice, pitch);
    if (err == AUDIO_OK) {
        audio_voice_mirror[voice].pitch = pitch;
        audio_voice_mirror[voice].sent |= SENT_PITCH;
    }
    return err;
}

u8 audioSetADSR(u8 voice, u8 attack, u8 decay, u8 sustain, u8 release) {
    u8 adsr1, adsr2, err;
    if (voice >= AUDIO_MAX_VOICES) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    adsr1 = (u8)(0x80 | ((decay & 0x07) << 4) | (attack & 0x0F));
    adsr2 = (u8)(((sustain & 0x07) << 5) | (release & 0x1F));
    err = cmd_post(OP_VADSR, voice, (u16)((u16)adsr2 << 8 | adsr1));
    if (err == AUDIO_OK) {
        audio_voice_mirror[voice].env_set = 1;
    }
    return err;
}

u8 audioSetGain(u8 voice, u8 mode) {
    u8 err;
    if (voice >= AUDIO_MAX_VOICES) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    /* driver also zeroes VxADSR1 so GAIN mode actually applies */
    err = cmd_post(OP_VGAIN, voice, mode);
    if (err == AUDIO_OK) {
        audio_voice_mirror[voice].env_set = 1;
    }
    return err;
}

/*============================================================================
 * Sample management
 *============================================================================*/

/**
 * @brief Send size bytes (3 at least) to dst of the sound CPU's memory:
 *        one whole LOAD of the protocol. The driver is back in its command
 *        loop when this returns.
 * @return AUDIO_OK or AUDIO_ERR_TIMEOUT
 */
static u8 load_block_locked(u16 dst, const u8 *brrData, u16 size);

static u8 load_block(u16 dst, const u8 *brrData, u16 size) {
    u8 err;

    audio_port_lock++;          /* the whole stream: no queued command in between */
    err = load_block_locked(dst, brrData, size);
    audio_port_lock--;
    return err;
}

static u8 load_block_locked(u16 dst, const u8 *brrData, u16 size) {
    u16 spin, full;
    u8 idx, tail;

    full = size / 3;
    tail = (u8)(size - full * 3);
    if (cmd_send(OP_LOAD_SIZE, tail, full) != AUDIO_OK ||
        cmd_send(OP_LOAD, 0, dst) != AUDIO_OK) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }

    /* The stream, three bytes an exchange: data on IO1-IO3, then the
     * exchange's index on IO0, which the driver echoes once it has stored
     * them. In assembly (audio_stream.asm): one byte an exchange from
     * compiled C cost 1,766 master cycles a byte on examples/audio/soundboard
     * (2026-10-10). */
    if (audio_stream_blocks(brrData, full, tail) != 0) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }

    /* Epilogue (audio_driver.spc700.asm, load_done): every value one side
     * waits for is held by the other until answered. The driver still
     * shows the echo of the last exchange; we show an end mark that cannot
     * be an index we were showing; it answers with the mark; we park the
     * latch at 0; it shows 0, and only then may another command go.
     * Until the evening of 2026-10-10 the driver showed its mark right
     * after the last echo, which then lasted about 40 of its cycles: an NMI
     * taken here in that window made the stream time out. */
    /* the last index sent: exchanges are numbered from 0 */
    idx = (u8)(full + (tail ? 1 : 0) - 1) == 0xFF ? 0x7F : 0xFF;
    APU_IO0 = idx;
    for (spin = 0; spin < ACK_SPIN_MAX; spin++) {
        if (APU_IO0 == idx) {
            break;
        }
    }
    if (spin == ACK_SPIN_MAX) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }
    APU_IO0 = 0;
    for (spin = 0; spin < ACK_SPIN_MAX; spin++) {
        if (APU_IO0 == 0) {
            break;
        }
    }
    if (spin == ACK_SPIN_MAX) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }

    return AUDIO_OK;
}

u8 audioLoadSample(u8 id, const u8 *brrData, u16 size, u16 loopPoint) {
    if (id >= AUDIO_MAX_SAMPLES || id == step_id) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    if (!audio_ready) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }
    if (size == 0 || (u16)(sample_ceil - sample_next_free) < size) {
        return audio_refuse(AUDIO_ERR_NO_MEMORY);
    }
    if (load_block(sample_next_free, brrData, size) != AUDIO_OK ||
        cmd_send(OP_DIR_SET, id, loopPoint) != AUDIO_OK) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }

    sample_mirror[id].spcAddress = sample_next_free;
    sample_mirror[id].size = size;
    sample_mirror[id].loopPoint = loopPoint;
    sample_mirror[id].flags = 1;
    sample_mirror[id].reserved = 0;
    sample_next_free += size;
    return AUDIO_OK;
}

u8 audioLoadSampleBegin(u8 id, const u8 *brrData, u16 size, u16 loopPoint) {
    if (id >= AUDIO_MAX_SAMPLES || step_id != 0xFF) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    if (!audio_ready) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }
    if (size < 3 || (u16)(sample_ceil - sample_next_free) < size) {
        return audio_refuse(AUDIO_ERR_NO_MEMORY);
    }
    /* The place is taken now, so a sample loaded meanwhile goes above it;
     * the slot stays "not loaded" until the last step. */
    sample_mirror[id].spcAddress = sample_next_free;
    sample_mirror[id].size = size;
    sample_mirror[id].loopPoint = loopPoint;
    sample_mirror[id].flags = 0;
    sample_mirror[id].reserved = 0;
    step_id = id;
    step_src = brrData;
    step_left = size;
    step_dst = sample_next_free;
    step_loop = loopPoint;
    sample_next_free += size;
    return AUDIO_OK;
}

/* Give up the load in steps: its place comes back if nothing was loaded
 * above it. */
static void step_cancel(void) {
    u8 id = step_id;

    step_id = 0xFF;
    if ((u16)(sample_mirror[id].spcAddress + sample_mirror[id].size)
            == sample_next_free) {
        sample_next_free = sample_mirror[id].spcAddress;
    }
}

u16 audioLoadSampleStep(u16 maxBytes) {
    u16 n;

    if (step_id == 0xFF) {
        return 0;
    }
    /* Three bytes an exchange: a step is a multiple of 3, and takes the
     * last one or two bytes with it rather than leave them for a step the
     * protocol has no shape for. */
    n = maxBytes < 3 ? 3 : maxBytes - maxBytes % 3;
    if (n >= step_left || step_left - n < 3) {
        n = step_left;
    }
    if (load_block(step_dst, step_src, n) != AUDIO_OK) {
        step_cancel();
        return AUDIO_LOAD_FAILED;
    }
    step_src += n;
    step_dst += n;
    step_left -= n;
    if (step_left) {
        return step_left;
    }
    /* Whole: the directory entry, from the sample's first byte and not
     * from the last step's. */
    if (cmd_send(OP_LOAD_BASE, 0, sample_mirror[step_id].spcAddress) != AUDIO_OK ||
        cmd_send(OP_DIR_SET, step_id, step_loop) != AUDIO_OK) {
        step_cancel();
        return AUDIO_LOAD_FAILED;
    }
    sample_mirror[step_id].flags = 1;
    step_id = 0xFF;
    return 0;
}

/*----------------------------------------------------------------------------
 * Samples at an address the game chooses (a resident core plus a swap area
 * of fixed places). Only these two functions and at_place_free() /
 * at_place_take() are new: a ROM that does not call them links none of it
 * (one section per function, wlalink -d), and the functions above are
 * unchanged.
 *
 * The allocator's one invariant: every loaded sample (and the load in
 * steps) ends at or below sample_next_free. A load at an address raises the
 * pointer to its end when it ends higher, and never lowers it, so an
 * ordinary load (always placed at the pointer) cannot land on it, and the
 * LIFO reclaim of audioUnloadSample() / step_cancel() — the pointer goes
 * back to the start of the freed sample when that sample ends exactly at
 * the pointer — cannot uncover a sample that is still loaded.
 *--------------------------------------------------------------------------*/

/* Is [addr, addr + size) inside the sample area and clear of every loaded
 * sample but slot id's own (a sample may be replaced in its old place) and
 * of the load in steps? addr < sample_ceil and size <= sample_ceil - addr:
 * the end cannot pass $FFFF. Every sample ends at or below sample_ceil
 * (audioSetEcho() refuses a ring under the pointer), so the sums below do
 * not wrap either. */
static u8 at_place_free(u8 id, u16 addr, u16 size) {
    u16 i;              /* u16: the loop then needs no byte masking */
    u16 end, s;

    if (addr < SAMPLE_BASE || addr >= sample_ceil
            || (u16)(sample_ceil - addr) < size) {
        return 0;
    }
    end = (u16)(addr + size);
    for (i = 0; i < AUDIO_MAX_SAMPLES; i++) {
        if (!sample_mirror[i].flags || i == id) {
            continue;
        }
        s = sample_mirror[i].spcAddress;
        if (addr < (u16)(s + sample_mirror[i].size) && s < end) {
            return 0;
        }
    }
    if (step_id != 0xFF) {
        s = sample_mirror[step_id].spcAddress;
        if (addr < (u16)(s + sample_mirror[step_id].size) && s < end) {
            return 0;
        }
    }
    return 1;
}

/* Record slot id at [addr, addr + size), not playable yet (flags 0), and
 * raise the pointer past it if it ends higher. */
static void at_place_take(u8 id, u16 addr, u16 size, u16 loopPoint) {
    u16 end = (u16)(addr + size);

    sample_mirror[id].spcAddress = addr;
    sample_mirror[id].size = size;
    sample_mirror[id].loopPoint = loopPoint;
    sample_mirror[id].flags = 0;
    sample_mirror[id].reserved = 0;
    if (end > sample_next_free) {
        sample_next_free = end;
    }
}

u8 audioLoadSampleAt(u8 id, u16 spcAddr, const u8 *brrData, u16 size,
                     u16 loopPoint) {
    if (id >= AUDIO_MAX_SAMPLES || id == step_id) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    if (!audio_ready) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }
    if (size == 0 || !at_place_free(id, spcAddr, size)) {
        return audio_refuse(AUDIO_ERR_NO_MEMORY);
    }
    /* Taken before the first byte: the slot's old bytes may be the ones
     * overwritten, so it is "not loaded" until its new entry is written,
     * and stays so if the driver stops answering half-way. */
    at_place_take(id, spcAddr, size, loopPoint);
    if (load_block(spcAddr, brrData, size) != AUDIO_OK ||
        cmd_send(OP_DIR_SET, id, loopPoint) != AUDIO_OK) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }
    sample_mirror[id].flags = 1;
    return AUDIO_OK;
}

u8 audioLoadSampleBeginAt(u8 id, u16 spcAddr, const u8 *brrData, u16 size,
                          u16 loopPoint) {
    if (id >= AUDIO_MAX_SAMPLES || step_id != 0xFF) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    if (!audio_ready) {
        return audio_refuse(AUDIO_ERR_TIMEOUT);
    }
    if (size < 3 || !at_place_free(id, spcAddr, size)) {
        return audio_refuse(AUDIO_ERR_NO_MEMORY);
    }
    /* From here on, audioLoadSampleStep() and audioUnloadSample() treat it
     * as any load in steps: the directory entry is written by the last
     * step, from spcAddress. */
    at_place_take(id, spcAddr, size, loopPoint);
    step_id = id;
    step_src = brrData;
    step_left = size;
    step_dst = spcAddr;
    step_loop = loopPoint;
    return AUDIO_OK;
}

void audioUnloadSample(u8 id) {
    if (id < AUDIO_MAX_SAMPLES && id == step_id) {
        step_cancel();          /* being loaded in steps: give it up */
        return;
    }
    if (id >= AUDIO_MAX_SAMPLES || !sample_mirror[id].flags) {
        return;
    }
    sample_mirror[id].flags = 0;
    /* LIFO reclaim only: memory returns when the freed sample is the
     * most recently loaded one. No compaction in v2 (documented). */
    if ((u16)(sample_mirror[id].spcAddress + sample_mirror[id].size)
            == sample_next_free) {
        sample_next_free = sample_mirror[id].spcAddress;
    }
}

u8 audioGetSampleInfo(u8 id, AudioSample *info) {
    if (id >= AUDIO_MAX_SAMPLES || !info) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    if (!sample_mirror[id].flags) {
        return audio_refuse(AUDIO_ERR_NOT_LOADED);
    }
    /* Field-by-field on purpose: struct assignment is not lowered by
     * the w65816 backend yet (QBE blit — see the compiler issue; the
     * emitter now hard-fails on it instead of dropping the copy). */
    info->spcAddress = sample_mirror[id].spcAddress;
    info->size = sample_mirror[id].size;
    info->loopPoint = sample_mirror[id].loopPoint;
    info->flags = sample_mirror[id].flags;
    info->reserved = sample_mirror[id].reserved;
    return AUDIO_OK;
}

u16 audioGetFreeMemory(void) {
    return (u16)(sample_ceil - sample_next_free);
}

/*============================================================================
 * Playback
 *============================================================================*/

/* pan 0..15 -> L/R 7-bit volumes, linear crossfade scaled by vol.
 * 16 positions have no exact middle, so the right weight skips the 8/16
 * step: pan 8 (AUDIO_PAN_CENTER) gives L = R = vol/2, 0 is hard left, 15
 * hard right. Until 2026-10-04 the weights were pan/15 and (15-pan)/15,
 * which put the centre at L = 7/15, R = 8/15 (59 / 67 for vol 127). */
/* The right weight of a pan: 0 (hard left) to 16 (hard right), 8 at centre. */
static u8 pan_weight(u8 pan) {
    if (pan > AUDIO_PAN_RIGHT) {
        pan = AUDIO_PAN_RIGHT;
    }
    return (u8)((pan <= AUDIO_PAN_CENTER) ? pan : pan + 1);
}

static void pan_to_lr(u8 vol, u8 pan, u8 *l, u8 *r) {
    u8 w = pan_weight(pan);
    /* the three positions most voices sit at need no multiply */
    if (w == 0) {
        *r = 0;
    } else if (w == 16) {
        *r = vol;
    } else if (w == 8) {
        *r = (u8)(vol >> 1);
    } else {
        *r = (u8)(((u16)vol * w) >> 4);
    }
    *l = (u8)(vol - *r);
}

void audioSetVoicePan(u8 voice, u8 pan) {
    if (voice < AUDIO_MAX_VOICES) {
        audio_voice_mirror[voice].pan = pan > AUDIO_PAN_RIGHT ? AUDIO_PAN_RIGHT : pan;
    }
}

/* audioSetVoiceVolumePitch() is in audio_vset.asm: the path a sequencer
 * takes at every tick. It shares audio_pending, audio_seq and
 * audio_voice_mirror with this file. */

u8 audioPlaySampleEx(u8 sampleId, u8 volume, u8 pan, u16 pitch) {
    return audioPlaySampleOn(AUDIO_VOICE_AUTO, sampleId, volume, pan, pitch);
}

u8 audioPlaySampleOn(u8 voice, u8 sampleId, u8 volume, u8 pan, u16 pitch) {
    u8 l, r;
    u16 lr;
    VoiceMirror *vm;

    if (sampleId >= AUDIO_MAX_SAMPLES || !sample_mirror[sampleId].flags
            || !audio_ready) {
        return AUDIO_VOICE_NONE;
    }
    if (volume > AUDIO_VOL_MAX) {
        volume = AUDIO_VOL_MAX;
    }
    if (pitch > 0x3FFF) {
        pitch = 0x3FFF;
    }

    if (voice == AUDIO_VOICE_AUTO) {
        voice = audio_rr_voice;
        audio_rr_voice = (u8)((audio_rr_voice + 1) & (AUDIO_MAX_VOICES - 1));
    } else if (voice >= AUDIO_MAX_VOICES) {
        return AUDIO_VOICE_NONE;
    }

    /* A note is up to four commands — volume, pitch, envelope, key on —
     * and only the ones that change anything are sent: the driver keeps
     * what a voice was given. A voice replayed at the same volume and the
     * same pitch is one command; a melody on one voice, two a note. */
    pan_to_lr(volume, pan, &l, &r);
    lr = (u16)((u16)r << 8 | l);
    vm = &audio_voice_mirror[voice];
    vm->pan = pan;
    if ((!(vm->sent & SENT_VOL) || vm->vol_lr != lr)
            && (!(vm->sent & SENT_PITCH) || vm->pitch != pitch)) {
        /* both change: one VSET (volume split by the driver's pan weight,
         * and pitch) instead of VVOL then VPITCH. The note is two
         * handshakes, VSET then KON, when the envelope is already set;
         * a pan that changed costs one VPAN in front, as VVOL did before. */
        if (audioSetVoiceVolumePitch(voice, volume, pitch) != AUDIO_OK) {
            return AUDIO_VOICE_NONE;
        }
        /* the driver holds this volume and pitch: what the mirror cleared
         * for an inner pan is nothing left to send */
        vm->sent |= SENT_VOL;
        vm->vol_lr = lr;
    }
    if (!(vm->sent & SENT_VOL) || vm->vol_lr != lr) {
        if (cmd_post(OP_VVOL, voice, lr) != AUDIO_OK) {
            return AUDIO_VOICE_NONE;
        }
        vm->vol_lr = lr;
        vm->sent |= SENT_VOL;
    }
    if (!(vm->sent & SENT_PITCH) || vm->pitch != pitch) {
        if (cmd_post(OP_VPITCH, voice, pitch) != AUDIO_OK) {
            return AUDIO_VOICE_NONE;
        }
        vm->pitch = pitch;
        vm->sent |= SENT_PITCH;
    }
    if (!vm->env_set && !(vm->sent & SENT_ENV)) {
        if (cmd_post(OP_VADSR, voice,
                     (u16)(DEFAULT_ADSR2 << 8 | DEFAULT_ADSR1)) != AUDIO_OK) {
            return AUDIO_VOICE_NONE;
        }
        vm->sent |= SENT_ENV;
    }
    if (cmd_post(OP_KON, voice, sampleId) != AUDIO_OK) {
        return AUDIO_VOICE_NONE;
    }

    vm->sample_id = sampleId;
    vm->volume = volume;
    vm->pan = pan;
    return voice;
}

u8 audioPlaySample(u8 sampleId) {
    return audioPlaySampleEx(sampleId, AUDIO_VOL_MAX, AUDIO_PAN_CENTER,
                             AUDIO_PITCH_DEFAULT);
}

void audioGetVoiceState(u8 voice, AudioVoiceState *state) {
    if (voice >= AUDIO_MAX_VOICES || !state) {
        return;
    }
    /* The one DSP->CPU read: the voice's live envelope. Everything
     * else is answered from the WRAM mirror. */
    state->active = 0;
    if (cmd_send(OP_ENVX, voice, 0) == AUDIO_OK && APU_IO1 > 0) {
        state->active = 1;
    }
    state->sampleId = audio_voice_mirror[voice].sample_id;
    state->volume = audio_voice_mirror[voice].volume;
    state->pan = audio_voice_mirror[voice].pan;
    state->pitch = audio_voice_mirror[voice].pitch;
}

/*============================================================================
 * Echo
 *============================================================================*/

u8 audioSetEcho(u8 delay, s8 feedback, s8 volumeL, s8 volumeR) {
    u8 err, round;
    u16 ring;
    if (delay < AUDIO_ECHO_DELAY_MIN) {
        delay = AUDIO_ECHO_DELAY_MIN;
    }
    if (delay > 7) {
        /* 7 x 2 KB is the documented cap: 14 KB of the sample area. */
        delay = 7;
    }
    /* The ring takes the top delay x 2 KB under $FF00. Samples already
     * loaded may be there: the driver clears the ring when it sets it up,
     * so say no rather than erase them. A shorter delay than the last one
     * gives the difference back to the sample area. */
    ring = (u16)(ECHO_RING_END - ((u16)delay << 11));
    if (sample_next_free > ring) {
        return audio_refuse(AUDIO_ERR_NO_MEMORY);
    }
    sample_ceil = ring;
    /* EFB rides the FIR command as tap index 8 (same signed-byte shape),
     * keeping ECHO_CFG's params free for EDL + both volumes. */
    err = cmd_post(OP_ECHO_FIR, 8, (u16)(u8)feedback);
    if (err != AUDIO_OK) {
        return err;
    }
    err = cmd_post(OP_ECHO_CFG, delay,
                   (u16)((u16)(u8)volumeR << 8 | (u8)volumeL));
    if (err != AUDIO_OK) {
        return err;
    }
    /* The driver keeps the ring's writes off until the ring it replaces
     * has run to its end (a new EDL is taken there and not before: up to
     * 240 ms the first time, 16 ms per unit of the last delay after), then
     * clears the new one. That is longer than one bounded wait. */
    for (round = 0; round < 12; round++) {
        audio_pending = (u8)((audio_seq << 6) | OP_ECHO_CFG);
        if (cmd_wait() == AUDIO_OK) {
            return AUDIO_OK;
        }
    }
    return audio_refuse(AUDIO_ERR_TIMEOUT);
}

u8 audioSetEchoFilter(const s8 fir[8]) {
    u8 i, err;
    if (!fir) {
        return audio_refuse(AUDIO_ERR_INVALID_ID);
    }
    for (i = 0; i < 8; i++) {
        err = cmd_post(OP_ECHO_FIR, i, (u16)(u8)fir[i]);
        if (err != AUDIO_OK) {
            return err;
        }
    }
    return AUDIO_OK;
}

u8 audioEnableEcho(u8 voiceMask) {
    return cmd_post(OP_ECHO_ON, voiceMask, 0);
}

u8 audioDisableEcho(void) {
    /* Mask 0 makes the driver also mute EVOL and stop ring writes. */
    return cmd_post(OP_ECHO_ON, 0, 0);
}

u8 audioReleaseEcho(void) {
    u8 err;
    /* p1 = 1: the driver also forgets the ring, and acks only once the DSP
     * has stopped writing it. Wait for that ack before the CPU side hands
     * the memory to the samples: a load right after must find it free. */
    err = cmd_send(OP_ECHO_ON, 0, 1);
    if (err != AUDIO_OK) {
        return err;
    }
    sample_ceil = SAMPLE_CEIL_FULL;
    return AUDIO_OK;
}
