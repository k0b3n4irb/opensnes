; Memory map for SPC700 (APU) code assembly
; Used by wla-spc700 to assemble APU-side programs into flat binaries
; (two-stage build like the GSU: wla-spc700 -> wlalink -b -> .incbin).
; The image is uploaded to APU RAM by the lib's apuUpload(); addresses
; inside the program are absolute APU RAM addresses — the .ORG below
; positions code relative to the upload base ($0200, mirroring krom's
; SPCRAM convention). One 64KB bank covers the whole APU address space.

.MEMORYMAP
    SLOTSIZE $10000
    DEFAULTSLOT 0
    SLOT 0 START $0000 SIZE $10000
.ENDME

.ROMBANKSIZE $10000
.ROMBANKS 1

; Cooperative hot-swap protocol — the SPC700 half of the lib's
; apuReset(). The 65816 writes APU_RESET_MAGIC to CPUIO0; a program
; that wants to be swappable polls for it inside its wait loops (the
; check is 3 instructions on the not-taken path, 9 cycles — cheap enough
; for a per-millisecond timer loop). On match:
;   1. read CPUIO0 a second time and go on only if it agrees: a port read
;      while the S-CPU writes it can return a wrong value (snesdev wiki,
;      Errata, S-SMP: "A SPC700 program may want to read twice and only
;      proceed when two subsequent reads have the same value"), and a false
;      $FE would throw the program away;
;   2. KOFF all voices, then let the release run out before anything is
;      muted. Key-off puts a voice in Release, whose envelope "will
;      decrease by 8 every sample ... until it reaches 0" (anomie's S-DSP
;      doc, fullsnes); the envelope is 11 bits (snesdev wiki, DSP
;      envelopes), so 2047 / 8 = 256 samples at most, plus up to 2 samples
;      before KOFF is polled ("KOFF is polled every second sample"). Muting
;      10 cycles after the KOFF, as this macro did until 2026-12-02, cut
;      every voice at full level: luna audio-check found the cut on
;      examples/audio/apu_switch, and testing/fixtures/stress/apu_reset
;      measures it;
;   3. in the same loop, bring both echo volumes to 0 one step at a time:
;      echo-write disable "doesn't disable echo-reads (ie. echo buffer is
;      still output, unless Echo Volume L+R or FIR0..7 are set to zero)"
;      (fullsnes, FLG), and the mute only switches the amplifier off, so a
;      live echo tail cut by the mute is the same click. 128 steps at most;
;   4. FLG = $E0: soft reset + mute + echo writes off (the output is 0 by
;      then). The IPL boot ROM never writes FLG, so a program that hands
;      the APU back to it is asked to leave FLG at $E0 first, the value
;      FLG takes at power-on and at reset (snesdev wiki, S-DSP registers,
;      FLG: https://snes.nesdev.org/wiki/S-DSP_registers; fullsnes, FLG):
;      the next program meets the DSP as a cold boot leaves it. Bit 7 keys
;      every voice off and sets every envelope to 0 (fullsnes, FLG), but the
;      echo is still processed under it (snesdev wiki, same page; anomie's
;      S-DSP doc): it does not replace steps 2 and 3. The macro wrote $60
;      (no soft reset) until 2026-12-02. Then zero output ports 0/1 (the ack
;      apuReset() waits on), re-enable the IPL ROM with input latches
;      cleared, and jump back to the boot ROM at $FFC0, ready for the next
;      apuUpload()/apuExecute(). KOFF stays $FF and FLG bit 7 stays set:
;      every program run after the swap must write FLG with bit 7 clear
;      (and KOFF 0) in its start-up, before any KON, or it stays silent;
;      the start-up a cold boot already asks for.
; The loop: 256 turns of 50 to 70 cycles (12 800 to 17 920 SPC700 cycles,
; 400 to 560 samples, 12.5 to 17.5 ms), against the 258 samples the release
; needs at most. The IPL clears its zero page before it shows $AA/$BB (some
; 2 400 cycles), so the last echo write (within one sample of the FLG write:
; anomie's S-DSP doc reads the bit at cycles 28-29) lands long before any
; upload.
; Size: 70 bytes inline (30 until 2026-12-02). A wait loop that branches
; back over the macro keeps 56 bytes of its own code at most: past
; that, the link refuses the branch ("Too large distance": a build error,
; never a silent one; measured with 60 bytes).
; Registers: A, Y and the flags on the reset path only (the program is left
; for good); A and the flags on the not-taken path, as before.
.DEFINE APU_RESET_MAGIC $FE

.MACRO APU_CHECK_RESET
    mov a, $F4              ; CPUIO0: reset requested?
    cmp a, #APU_RESET_MAGIC
    bne _no_reset\@
    cmp a, $F4              ; and the next read says so too
    bne _no_reset\@
    mov $F2, #$5C           ; DSP KOFF: every voice to Release
    mov $F3, #$FF
    mov y, #$00             ; 256 turns
_fade\@:
    mov $F2, #$2C           ; EVOLL one step toward 0
    mov a, $F3
    beq _evl_zero\@
    bpl _evl_down\@
    inc a                   ; negative: +2 -1 = one step up
    inc a
_evl_down\@:
    dec a
    mov $F3, a
_evl_zero\@:
    mov $F2, #$3C           ; EVOLR one step toward 0
    mov a, $F3
    beq _evr_zero\@
    bpl _evr_down\@
    inc a
    inc a
_evr_down\@:
    dec a
    mov $F3, a
_evr_zero\@:
    xcn a                   ; 4 x 5 cycles: a turn takes 50 cycles at least
    xcn a
    xcn a
    xcn a
    dbnz y, _fade\@
    mov $F2, #$6C           ; DSP FLG: soft reset + mute + echo writes off
    mov $F3, #$E0
    mov a, #$00
    mov $F4, a              ; output ports 0/1 = 0: ack to apuReset()
    mov $F5, a
    mov $F1, #$B0           ; CONTROL: IPL ROM on, input latches cleared,
                            ; timers off
    jmp !$FFC0              ; back to the IPL boot ROM
_no_reset\@:
.ENDM
