;----------------------------------------------------------------------
; apu_send3 fixture, case 13: u16 dp_guard(void)
;
; Fills the main thread's compiler scratch tcc__r1 .. tcc__r3h with a
; pattern and reads it back, again and again, until the nmiSetLag()
; callback of main.c sets cb_finished; returns the number of words found
; changed. The callback calls apuSend3() meanwhile: its scratch must be
; the NMI's direct page, never this one. The rounds go to dpg_rounds.
;----------------------------------------------------------------------

.SECTION ".text.dp_guard" SUPERFREE

dp_guard:
    php
    rep #$30
    .ACCU 16
    .INDEX 16
    ldx.w #0                    ; words found changed
    ldy.w #0                    ; rounds
@fill:
    lda.w #$A55A
    sta.b tcc__r1
    sta.b tcc__r1h
    sta.b tcc__r2
    sta.b tcc__r2h
    sta.b tcc__r3
    sta.b tcc__r3h
@check:
    iny
    lda.b tcc__r1
    cmp.w #$A55A
    bne @bad
    lda.b tcc__r1h
    cmp.w #$A55A
    bne @bad
    lda.b tcc__r2
    cmp.w #$A55A
    bne @bad
    lda.b tcc__r2h
    cmp.w #$A55A
    bne @bad
    lda.b tcc__r3
    cmp.w #$A55A
    bne @bad
    lda.b tcc__r3h
    cmp.w #$A55A
    bne @bad
    sep #$20
    .ACCU 8
    lda.l cb_finished
    rep #$20
    .ACCU 16
    beq @check
    tya
    sta.l dpg_rounds
    txa
    plp
    rtl
@bad:
    .ACCU 16
    inx
    bra @fill

.ENDS
