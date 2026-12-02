;----------------------------------------------------------------------
; apu_reset fixture — the program apuReset() takes away: one sine tone
; through a running echo, and APU_CHECK_RESET polled in a tight loop.
;
; Voice 0 plays a looped one-block BRR sine (16 samples, 250 Hz at pitch
; $0200) with a slow attack and no decay, so the only abrupt change the
; output can show is the one the reset makes. The echo (EDL 2, $E000-$EFFF,
; feedback $40) is fed by the voice: a mute that cuts it is heard too.
;
; Memory: code $0200, sample directory $0600, BRR $0700, echo $E000-$EFFF.
;----------------------------------------------------------------------

.include "memmap_spc700.inc"

.MACRO WDSP ARGS reg, val
    mov $F2, #reg
    mov $F3, #val
.ENDM

.BANK 0 SLOT 0
.ORG $0200

start:
    WDSP $6C, $20       ; FLG: echo writes off, not muted
    WDSP $4C, $00       ; KON clear
    WDSP $5C, $FF       ; KOFF everything a previous program left
    WDSP $2D, $00       ; PMON off
    WDSP $3D, $00       ; NON off
    WDSP $4D, $00       ; EON off
    WDSP $2C, $00       ; EVOLL
    WDSP $3C, $00       ; EVOLR
    WDSP $5D, $06       ; DIR: directory page $0600
    WDSP $5C, $00       ; end the KOFF
    WDSP $0C, $60       ; MVOLL
    WDSP $1C, $60       ; MVOLR

    WDSP $00, $40       ; V0 VOLL
    WDSP $01, $40       ; V0 VOLR
    WDSP $02, $00       ; V0 PITCHL
    WDSP $03, $02       ; V0 PITCHH: $0200, 250 Hz for 16 samples a period
    WDSP $04, $00       ; V0 SRCN 0
    WDSP $05, $89       ; V0 ADSR1: ADSR on, attack 9, decay 0
    WDSP $06, $E0       ; V0 ADSR2: sustain level 7 (full), sustain rate 0

    ; echo: the ring is placed and sized with writes off, then the delay the
    ; DSP may still be running (any, at power-on: up to 240 ms) is waited out
    ; before the ring is cleared and written (snesdev wiki, Errata, S-DSP)
    WDSP $6D, $E0       ; ESA: $E000
    WDSP $7D, $02       ; EDL: 2 (32 ms, 4 KB)
    mov y, #$00
    mov $10, #$00
-   dbnz y, -           ; 256 x 256 turns of 6 cycles: 0.38 s
    dbnz $10, -
    mov a, #$00
    mov x, #$10         ; 16 pages
    mov y, #$00
clear:
    mov !$E000+y, a
    inc y
    bne clear
    inc !clear+2        ; next page
    dec x
    bne clear

    WDSP $0D, $40       ; EFB
    WDSP $0F, $7F       ; FIR0
    WDSP $1F, $00
    WDSP $2F, $00
    WDSP $3F, $00
    WDSP $4F, $00
    WDSP $5F, $00
    WDSP $6F, $00
    WDSP $7F, $00
    WDSP $4D, $01       ; EON: voice 0 into the echo
    WDSP $2C, $28       ; EVOLL
    WDSP $3C, $28       ; EVOLR
    WDSP $6C, $00       ; FLG: echo writes on
    WDSP $4C, $01       ; KON voice 0

loop:
    APU_CHECK_RESET     ; templates/memmap_spc700.inc
    bra loop

.ORG $0600
    .dw $0700, $0700    ; sample 0: start, loop

.ORG $0700
    ; one looped block, range 12, filter 0: a 16-sample sine of amplitude 7
    .db $C3, $03, $56, $76, $53, $0D, $BA, $9A, $BD
