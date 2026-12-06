;----------------------------------------------------------------------
; apu_exec fixture: the helpers of main.c that need cycle control.
;
; u16 find_wait(void)
;   Locates apuExecute's wait in the ROM: wait_lo = the address after its
;   `sta.w $2140` (8D 40 21, the command), wait_hi = the address of the
;   `stz.w $2140` (9C 40 21) its success path starts with, both in its
;   first $40 bytes. An interrupted PC in [wait_lo, wait_hi) is inside the
;   wait: the command is written, its answer not yet seen. Returns 0 when
;   both were found.
;
; void wait_line_delay(u16 line, u16 delay)
;   Polls the vertical beam counter (OPVCT, latched by a read of $2137)
;   until it reads `line` (low byte compared: lines 0..255), then turns
;   `delay` times through `dex / bne` (36 master cycles a turn from
;   SlowROM, 30 from FastROM). The caller then calls apuExecute(): its
;   command write lands at a point of the frame swept by `delay`.
;
; void busy_cb(void)   (the nmiSetLag() callback)
;   Records, while cb_armed is set (then clears it), where the NMI took the
;   main thread: cb_pc and cb_x, the interrupted PC and X (X is
;   apuExecute's poll counter there: 65 536 minus the polls done), and
;   cb_hit = 1 when the PC is in [wait_lo, wait_hi) in apuExecute's bank
;   (mirrors folded). Then it burns BUSY_TURNS turns of `dex / bne`: some
;   2 500 master cycles of NMI (2 100 from FastROM), against the 460 the
;   echo lives once the program clears its port 0.
;
; The callback's stack, from NmiHandler (templates/crt0.asm): 1-3,s its
; return address (phk, pea), then the handler's pushes B (4,s), D (5,s),
; Y (7,s), X (9,s), A (11,s), then the interrupt frame: P (13,s),
; PC (14,s), PBR (16,s).
;----------------------------------------------------------------------

.DEFINE BUSY_TURNS 70

.SECTION ".text.apu_exec_probe" SUPERFREE

find_wait:
    php
    rep #$30
    .ACCU 16
    .INDEX 16
    lda.w #0
    sta.l wait_lo
    sta.l wait_hi
    ldx.w #0
@scan:
    lda.l apuExecute+1,x    ; operand $2140?
    cmp.w #$2140
    bne @next
    sep #$20
    .ACCU 8
    lda.l apuExecute,x
    cmp #$8D                ; sta.w abs: the command
    bne @not_sta
    rep #$20
    .ACCU 16
    lda.l wait_lo
    bne @next               ; the first one only
    txa
    clc
    adc.w #(apuExecute & $FFFF) + 3
    sta.l wait_lo
    bra @next
@not_sta:
    .ACCU 8
    cmp #$9C                ; stz.w abs
    rep #$20
    .ACCU 16
    bne @next
    lda.l wait_lo
    beq @next               ; only after the loop
    txa
    clc
    adc.w #(apuExecute & $FFFF)
    sta.l wait_hi
    bra @found
@next:
    .ACCU 16
    inx
    cpx.w #$0040
    bne @scan
    lda.w #1
    plp
    rtl
@found:
    lda.w #0
    plp
    rtl

wait_line_delay:
    php
    phb
    pea $0000
    plb
    plb                     ; DBR = $00 for the $21xx reads
    rep #$30
    .ACCU 16
    .INDEX 16
    lda 8,s                 ; line
    tay
    lda 6,s                 ; delay
    tax
    sep #$20
    .ACCU 8
    tya                     ; A = line (low byte)
    sta.b tcc__r0
@poll:
    lda.w $2137             ; latch the beam counters
    lda.w $213F             ; reset the OPVCT low/high selector
    lda.w $213D             ; OPVCT low byte
    cmp.b tcc__r0
    bne @poll
    cpx.w #0
    beq @done
@delay:
    dex
    bne @delay
@done:
    plb
    plp
    rtl

busy_cb:
    rep #$30
    .ACCU 16
    .INDEX 16
    sep #$20
    .ACCU 8
    lda.l cb_armed
    beq @busy
    lda #0
    sta.l cb_armed
    rep #$20
    .ACCU 16
    lda 9,s                 ; the interrupted X
    sta.l cb_x
    lda 14,s                ; the interrupted PC
    sta.l cb_pc
    sep #$20
    .ACCU 8
    lda 16,s                ; the interrupted PBR
    eor #:apuExecute
    and #$3F                ; $00/$80, $40/$C0 mirrors folded
    bne @busy
    rep #$20
    .ACCU 16
    lda 14,s
    cmp.l wait_lo
    bcc @busy
    cmp.l wait_hi
    bcs @busy
    sep #$20
    .ACCU 8
    lda #1
    sta.l cb_hit
@busy:
    rep #$30
    .ACCU 16
    .INDEX 16
    ldx.w #BUSY_TURNS
@turn:
    dex
    bne @turn
    rtl

.ENDS
