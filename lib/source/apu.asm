;==============================================================================
; APU (SPC700) raw access — the IPL boot-ROM protocol
;==============================================================================
; The S-SMP boots into a 64-byte IPL ROM that speaks a handshake protocol
; over the four APU I/O ports ($2140-$2143). These routines drive it from
; the 65816 side: wait for boot, upload a binary image into APU RAM, and
; start execution. The APU-side program is assembled by wla-spc700 (see
; make/common.mk's SPCSRC stage and templates/memmap_spc700.inc).
;
; This is the modern, ABI-lint-verified path — unlike audio.asm (the
; legacy snesmod ABI), every function here follows the cc65816 calling
; convention and is checked by check_asm_abi.py.
;
; Protocol reference: krom (Peter Lemon)'s SNES_SPC700.INC, reimplemented
; for the cc65816 ABI.
;==============================================================================

; The memory map of the flavour being built: one ROM links objects of one map
; (this file included memmap.inc alone until 2026-12-05, and no HiROM ROM
; could link the apu module: "ROMBANKMAPs don't match").
.ifdef SA1
.include "memmap_sa1.inc"
.else
.ifdef HIROM
.include "memmap_hirom.inc"
.else
.include "memmap.inc"
.endif
.endif

; apuReset(): passes of 65 536 polls its three waits share (see apuReset)
.DEFINE APU_RESET_PASSES 8

.SECTION ".apu_asm" SUPERFREE

;------------------------------------------------------------------------------
; u8 apuWaitBoot(void)
;------------------------------------------------------------------------------
; Waits until the IPL ROM signals readiness ($AA on IO0, $BB on IO1).
; Call once after reset (consoleInit does NOT do this), and again after
; re-running the boot ROM. Returns 0 when the IPL answered, 1 when it did
; not within 65 536 polls (at least 0.2 s: 66 master cycles a poll from
; FastROM, 82 from SlowROM; 15 frames measured on luna from SlowROM by
; testing/fixtures/stress/apu_reset — this line said "seven frames" until
; 2026-12-02, a figure nothing had measured):
; the IPL is not running — a driver already is, or the SPC700 is dead —
; and the old unbounded loop (until 2026-10-03) hung the CPU for ever,
; while audioInit() promised AUDIO_ERR_TIMEOUT.
;------------------------------------------------------------------------------
apuWaitBoot:
    php
    phb
    pea $0000
    plb
    plb                     ; DBR = $00 for $21xx access
    rep #$10
    .INDEX 16
    ldx #$0000              ; poll counter: 65 536 tries per byte
    sep #$20
    .ACCU 8

    lda #$AA
@wait_aa:
    cmp.w $2140             ; IPL ready signal on IO0
    beq @got_aa
    dex
    bne @wait_aa
    bra @timeout
@got_aa:
    sta.w $2140             ; clear a possible stale $CC
    lda #$BB
@wait_bb:
    cmp.w $2141             ; second ready byte on IO1
    beq @got_bb
    dex
    bne @wait_bb
@timeout:
    lda #$01
    bra @done
@got_bb:
    lda #$00
@done:
    rep #$20
    .ACCU 16
    and #$00FF
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; u8 apuUpload(const u8 *src, u16 spcAddr, u16 size)
;------------------------------------------------------------------------------
; Uploads `size` bytes from ROM/WRAM `src` (far pointer — bank honoured)
; into APU RAM at `spcAddr` via the IPL per-byte handshake: each data
; byte goes to IO1, its index low byte to IO0, and the IPL echoes the
; index back as the acknowledge.
;
; Returns 0 when every byte was acknowledged, 1 when the IPL did not answer
; one handshake (the begin command or a byte) within 65 536 polls: at least
; 0.2 s (66 master cycles a poll from FastROM, 82 from SlowROM; NMIs only
; make it longer), where the IPL answers in a few microseconds. Until
; 2026-12-02 each wait was unbounded and a dead or absent IPL froze the
; game. After a timeout the ports hold what was last written (the
; command or the index of the byte that went unanswered): the IPL session
; is lost, and apuWaitBoot() tells whether an IPL is there at all.
;
; Stack after PHP + PHB (cc65816 left-to-right, post-A6 4-byte pointers):
;   1,s     = B (PHB)
;   2,s     = P (PHP)
;   3-5,s   = return address
;   6-7,s   = size      (rightmost arg, pushed last)
;   8-9,s   = spcAddr
;   10-11,s = src low 16
;   12,s    = src bank
;   13,s    = pad
;
; Clobbers tcc__r0/tcc__r0h (far-pointer staging) and tcc__r1 (size) —
; caller-saved compiler scratch, standard for lib ASM.
; The bound costs 4 CPU cycles a byte when the echo is already there at the
; first poll (ldx #0, and a taken beq instead of an untaken bne).
;------------------------------------------------------------------------------
apuUpload:
    php
    phb
    pea $0000
    plb
    plb                     ; DBR = $00
    rep #$30
    .ACCU 16
    .INDEX 16

    lda 10,s                ; src low 16
    sta.b tcc__r0           ; DP far-pointer staging (low 16)
    sep #$20
    .ACCU 8
    lda 12,s                ; src bank
    sta.b tcc__r0h          ; DP far-pointer staging (bank)
    rep #$20
    .ACCU 16
    lda 6,s                 ; size
    bne @have_bytes         ; size 0: nothing to send (the first byte went
                            ; out before the end test until 2026-10-03, so
                            ; 0 meant 65 536 bytes)
    sep #$20
    .ACCU 8
    lda #$00
    bra @done
@have_bytes:
    .ACCU 16
    sta.b tcc__r1           ; loop bound (cpy has no stack-relative mode)
    lda 8,s                 ; spcAddr
    sta.w $2142             ; IO2/IO3 = target APU address (16-bit)

    sep #$20
    .ACCU 8
    lda.w $2140             ; begin-upload command: IO0 + $22
    clc
    adc #$22
    bne @cmd_ok             ; the IPL treats 0 as "no new command" —
    inc a                   ; krom: "special case fully verified"
@cmd_ok:
    sta.w $2141             ; command mirror on IO1
    sta.w $2140             ; command on IO0 starts the transfer
    ldx #$0000              ; 65 536 polls
@wait_begin:
    cmp.w $2140             ; IPL echoes the command when ready
    beq @begun
    dex
    bne @wait_begin
    bra @timeout

@begun:
    ldy #0
@byte_loop:
    lda [tcc__r0],y         ; data byte (24-bit pointer, bank honoured)
    sta.w $2141             ; data on IO1
    tya
    sta.w $2140             ; index low byte on IO0 = "byte ready"
    ldx #$0000              ; 65 536 polls, for each byte
@wait_ack:
    cmp.w $2140             ; IPL echoes the index = acknowledged
    beq @acked
    dex
    bne @wait_ack
    bra @timeout
@acked:
    iny
    cpy.b tcc__r1           ; all bytes sent?
    bne @byte_loop
    lda #$00
    bra @done

@timeout:
    lda #$01
@done:
    rep #$20
    .ACCU 16
    and #$00FF
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; u8 apuExecute(u16 spcAddr)
;------------------------------------------------------------------------------
; Ends the upload session and starts APU execution at `spcAddr`.
; Returns 0 when the IPL acknowledged the jump, 1 when it did not within
; 65 536 polls (at least 0.2 s, as apuUpload). On success IO0 is parked at
; $00; after a timeout the ports hold the command that went unanswered.
;
; The answer taken is any change of IO0 from the value it showed before
; the command (the IPL's last echo), not the command itself. The IPL echoes
; the command on its port 0 and jumps; the echo lives only until the program
; writes its own port 0. One that does so as its first act (mov $F4,#$00)
; clears it 22 SPC700 cycles later, some 460 master cycles: about seven
; polls, and an NMI or an IRQ of longer than that across the echo made the
; loop miss it, read the program's value for ever and return 1 after the
; whole bound with the program running (reported by a user of the SDK). The
; IPL writes its port 0
; at the echo only, so a changed value proves it took the command, and the
; program's own first write proves it as well. Left open: a program whose
; first write is the very value IO0 showed before the call (the last index
; apuUpload had echoed, (size - 1) & $FF) looks like "not started yet"
; (testing/fixtures/stress/apu_exec; apu.h says it). And called with no
; IPL session open, while a program of one's own runs, any change of its
; port 0 now reads as 0 where only the exact command did (a program that
; leaves the port alone still gives 1, apu_reset's dead program).
;
; Stack after PHP+PHB: 1,s = B, 2,s = P, 3-5,s = return address,
;   6-7,s = spcAddr
;------------------------------------------------------------------------------
apuExecute:
    php
    phb
    pea $0000
    plb
    plb                     ; DBR = $00
    rep #$30
    .ACCU 16
    .INDEX 16

    lda 6,s                 ; spcAddr
    sta.w $2142             ; IO2/IO3 = entry point

    sep #$20
    .ACCU 8
    stz.w $2141             ; IO1 = 0 selects "execute" (vs upload)
    lda.w $2140
    clc
    adc #$22
    sta.w $2140             ; command
    sec
    sbc #$22                ; A = IO0 before the command
    ldx #$0000              ; 65 536 polls
@wait_exec:
    cmp.w $2140             ; any other value: the IPL echoed the command
    bne @started            ; (or the program it started wrote its port)
    dex
    bne @wait_exec
    lda #$01
    bra @done
@started:
    stz.w $2140             ; park IO0 at $00 so a residual handshake byte
                            ; can never read as APU_RESET_MAGIC ($FE)
    lda #$00
@done:
    rep #$20
    .ACCU 16
    and #$00FF
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; u8 apuReset(void)
;------------------------------------------------------------------------------
; Cooperative APU hot-swap: ask the running APU program to return to the
; IPL boot ROM, then wait until the IPL is ready again. The APU program
; must poll CPUIO0 ($F4) for APU_RESET_MAGIC ($FE) and run the
; APU_CHECK_RESET idiom (templates/memmap_spc700.inc): release and fade
; out, leave DSP FLG = $E0 (soft reset + mute + echo writes off, as at
; power-on: the next program clears it itself), zero its output ports 0/1
; (the ack we wait on below), re-enable the IPL ROM and jump to $FFC0. On return, upload the next program with
; apuUpload()/apuExecute() — do NOT call apuWaitBoot() again.
;
; No stack args (void). Handshake, in order:
;   1. write $FE to IO0            (the request)
;   2. wait for IO0 output == $00  (program acked and is jumping to IPL;
;                                   pre-reset IO0 usually holds a non-zero
;                                   command echo; when it already reads 0
;                                   — the lib driver after a sample load —
;                                   step 3 does the waiting)
;   3. wait for $AA/$BB            (IPL up, same signal as cold boot)
;
; Returns 0 when the IPL answered, 1 when steps 2 and 3 together did not
; end within APU_RESET_PASSES x 65 536 polls. Until 2026-12-02 the waits
; were unbounded: a program that never polls (or a dead SPC700) froze the
; game. The bound, 8 passes, is at least 524 288 polls of 66 master cycles
; (FastROM; 82 from SlowROM; NMIs and refresh only make it longer):
; 1.61 s NTSC at the least, about 2.0 s from SlowROM. The longest legitimate
; wait it must cover: the lib driver busy in an echo configuration when the
; request lands (it does not poll there: 16.5 ms per unit of the old delay,
; 15 the first time, plus about 9 ms per unit of the new one, 7 at most:
; some 0.31 s), then APU_CHECK_RESET's release and fade (17.5 ms at most),
; then the IPL's start-up (some 2.4 ms): about 0.33 s, a fifth of the bound.
; A program of your own that polls only every few tens of ms is far inside.
;
; After a timeout, IO0 is written 0: the request is withdrawn, so a program
; that wakes up later does not throw itself away behind the caller's back.
; The APU state is then unknown; apuWaitBoot() says whether an IPL is
; there (a program that took the request in the last few ms before the
; withdrawal still goes to the IPL).
;------------------------------------------------------------------------------
apuReset:
    php
    phb
    pea $0000
    plb
    plb                     ; DBR = $00 for $21xx access
    rep #$10
    .INDEX 16
    sep #$20
    .ACCU 8

    lda #$FE
    sta.w $2140             ; APU_RESET_MAGIC on IO0
    ldy #APU_RESET_PASSES   ; one budget for the three waits:
    ldx #$0000              ;   Y passes of 65 536 polls
@wait_ack:
    lda.w $2140             ; program zeroes its output port 0 = ack
    beq @acked
    dex
    bne @wait_ack
    dey
    bne @wait_ack
    bra @timeout

@acked:
    lda #$AA
@wait_aa:
    cmp.w $2140             ; IPL ready signal on IO0
    beq @got_aa
    dex
    bne @wait_aa
    dey
    bne @wait_aa
    bra @timeout
@got_aa:
    sta.w $2140             ; clear a possible stale $CC (as apuWaitBoot)
    lda #$BB
@wait_bb:
    cmp.w $2141             ; second ready byte on IO1
    beq @got_bb
    dex
    bne @wait_bb
    dey
    bne @wait_bb
@timeout:
    stz.w $2140             ; withdraw the request
    lda #$01
    bra @done
@got_bb:
    lda #$00
@done:
    rep #$20
    .ACCU 16
    and #$00FF
    plb
    plp
    rtl

.ENDS

;------------------------------------------------------------------------------
; u8 apuSend3(const u8 *src, u16 count, u8 index, u8 mask, u16 done)
;------------------------------------------------------------------------------
; Streams `count` exchanges of three bytes to a program of one's own on the
; SPC700: for each, the three bytes on $2141, $2142, $2143, then its index on
; $2140; the next exchange waits for the SPC700 to echo the index on port 0.
; Index of exchange 0: `index`; of exchange i + 1: (index_i + 1) & mask. The
; last exchange is also taken as answered when port 0 reads `done` (0..255;
; APU_NO_DONE, $0100, accepts its index only). Returns 0 when every exchange
; was answered, 1 when one wait ran out of 65 536 polls.
;
; Its own section: a ROM that does not call it does not link it (-d).
;
; Stack after PHP + PHB (cc65816 pushes left to right; a pointer takes four
; bytes, address then bank then a pad):
;   1,s     = B (PHB)          6-7,s   = done   (rightmost, pushed last)
;   2,s     = P (PHP)          8-9,s   = mask
;   3-5,s   = return address   10-11,s = index
;                              12-13,s = count
;                              14-15,s = src low 16, 16,s = src bank
;
; Direct-page scratch, as the compiler uses it (relative to D: the main
; thread's registers, or the NMI's page from a callback):
;   tcc__r0, tcc__r0h  src (24 bits)
;   tcc__r1            exchanges left, this one included
;   tcc__r1h           the index the wait expects; tcc__r1h+1 the mask
;   tcc__r2            done
;   tcc__r2h           the offset in src of the exchange after the next
;   tcc__r3+1          the index of the next exchange
; and in registers, while a wait runs: X = bytes 0 and 1 of the next
; exchange, B (the accumulator's high byte) = its byte 2, A = the index
; expected, Y = the poll counter. The echo seen, the next exchange goes out
; in 22 CPU cycles (beq, stx, xba, sta, lda, sta).
;
; Writes: $2141 and $2142 as one 16-bit store (low byte first, both data);
; $2143 as an 8-bit store, since a 16-bit store there also writes $2144, a
; mirror of $2140; $2140 last. Between the write of an index and its echo,
; the CPU reads the next exchange's three bytes and computes its index (the
; SPC700 is busy taking the exchange): measured on luna, 931 master cycles
; an exchange against 1 180 when they are read after the echo (SlowROM,
; testing/fixtures/stress/apu_send3 built BENCH=1).
;
; The polls: `cmp.w $2140 / beq / dey / bne`, 11 CPU cycles, 66 master
; cycles from FastROM and 82 from SlowROM (a $21xx read is 6 master cycles,
; every fetch 6 or 8, the internal cycles 6): 65 536 polls are at least
; 4 325 376 master cycles, 0.20 s NTSC, as apuUpload. The last exchange's
; wait reads the port once and compares it twice: 19 CPU cycles a poll,
; 118 master cycles from FastROM, at least 0.36 s. NMIs only lengthen both.
;------------------------------------------------------------------------------

.SECTION ".text.apuSend3" SUPERFREE

apuSend3:
    php
    phb
    rep #$30
    .ACCU 16
    .INDEX 16
    lda 12,s                ; count
    bne @have_count
    plb                     ; count 0: nothing written, nothing waited for
    plp
    rtl                     ; A = 0
@have_count:
    sta.b tcc__r1
    lda 14,s                ; src low 16
    sta.b tcc__r0
    lda 6,s                 ; done
    sta.b tcc__r2
    sep #$20
    .ACCU 8
    lda 16,s                ; src bank
    sta.b tcc__r0h
    lda 8,s                 ; mask
    sta.b tcc__r1h+1
    lda 10,s                ; index
    sta.b tcc__r3+1
    pea $0000
    plb
    plb                     ; DBR = $00 for the $21xx stores

    ; the first exchange's bytes
    ldy.w #0
    rep #$20
    .ACCU 16
    lda [tcc__r0],y
    tax                     ; bytes 0 and 1
    sep #$20
    .ACCU 8
    iny
    iny
    lda [tcc__r0],y
    xba                     ; byte 2 in B
    iny
    sty.b tcc__r2h

@send:                      ; A 8 bits, X Y 16 bits; X, B = the bytes
    stx.w $2141             ; bytes 0 and 1 on $2141 then $2142
    xba
    sta.w $2143             ; byte 2, 8 bits (16 would write $2144 = $2140)
    lda.b tcc__r3+1
    sta.w $2140             ; the index, last: the SPC700 may take it now
    sta.b tcc__r1h          ; the echo to wait for
    ldy.b tcc__r1
    dey
    sty.b tcc__r1
    beq @last
    inc a                   ; the next index
    and.b tcc__r1h+1
    sta.b tcc__r3+1
    ldy.b tcc__r2h          ; the next exchange's bytes, while the SPC700
    rep #$20                ; takes this one
    .ACCU 16
    lda [tcc__r0],y
    tax
    sep #$20
    .ACCU 8
    iny
    iny
    lda [tcc__r0],y
    xba
    iny
    sty.b tcc__r2h
    lda.b tcc__r1h
    ldy.w #0                ; 65 536 polls
@wait:
    cmp.w $2140             ; the echo
    beq @send
    dey
    bne @wait
    bra @timeout

@last:                      ; A = the last index
    ldx.b tcc__r2
    cpx.w #$0100
    bcc +
    sta.b tcc__r2           ; no done value: compare with the index twice
+   ldx.w #0                ; 65 536 polls
@wait_last:
    lda.w $2140             ; one read, two values
    cmp.b tcc__r1h
    beq @ok
    cmp.b tcc__r2
    beq @ok
    dex
    bne @wait_last
@timeout:
    lda #$01
    bra @done
@ok:
    lda #$00
@done:
    rep #$20
    .ACCU 16
    and.w #$00FF
    plb
    plp
    rtl

.ENDS
