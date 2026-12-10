;==============================================================================
; OpenSNES - apustream: a data stream to APU RAM, carried by HDMA
;==============================================================================
; The CPU side of snes/apustream.h. Three HDMA channels write one "row" to
; the APU ports on every line of the picture: a pair ($2140-41, mode 1,
; indirect), a single ($2142, mode 0, indirect) and the row number ($2143,
; mode 0, indirect, from as_seq63 in ROM). The receiver (SPC700,
; apustream_recv.spc700.asm) stores the rows it is waiting for and
; acknowledges them; this side rewrites the HDMA tables from that
; acknowledge every frame. The table is a function of the acknowledge: a
; frame where the CPU is late replays the same rows, which the receiver
; ignores.
;
; An entry is m rows (1..63) to one destination D: 3m bytes, the plain bytes
; of D..D+3m-1 in ROM (pairs first, singles after), plus a 4-byte header
; record in the same bank (D lo, D hi, 2m, 0). A slot of the table is 6
; bytes per channel whatever row it resumes from (header record + rows
; record, 3 bytes each), so slot(seq) = (seq - b0) * 6, without an index.
;
; Two parts per frame:
;   apuStreamVblank()  in the vblank (NMI callback, or right after
;                      WaitForVBlank): reads the acknowledge, checks it,
;                      picks the slot of the acknowledged entry in the
;                      table built during the last picture, rewrites that
;                      slot's rows record if the entry resumes (and its
;                      header's line count, under a head hold), checks that
;                      V is still in the vblank, then points $43x2 at it.
;                      About 3 lines (measured on luna: devtools/apustreambench).
;   apuStreamUpdate()  during the picture: marks the entries done, works out
;                      which sequence numbers the receiver can have seen
;                      (the reach R: those starting before line RL), and
;                      builds the next table B (seqs c..R as they are, then
;                      ready entries of the same ROM bank, new seqs) and,
;                      if B has no new seq or the oldest ready entry is in
;                      another bank, a fallback table F at R+1 in that bank.
;
; What the design holds (each found necessary by measurement on the probe
; this module comes from):
;   - three table regions: the one displayed is never written; B and F go
;     to the two others (with two, F was rewritten while HDMA read it);
;   - a ready fallback F in the other bank, else one empty frame per bank
;     change and the current bank starves the other;
;   - a sequence number, once the receiver may have seen it (<= R), is never
;     given to another entry (RL = 240 >= the lines HDMA runs);
;   - the head hold (PAL): when a picture received nothing (the commit
;     resumes where the one before did, from a table that held that seq),
;     the receiver's tick fell just before line 0 and its deafness covered
;     the 2-line header; a 50 Hz tick against a 50.007 Hz frame kept that up
;     for up to 300 pictures in a row. The head slot of the next commits
;     then holds its header longer (8, 32, 127 lines, then back down by
;     halving the gap to the last hold seen dead, and HSTEP lines every HK
;     alive commits near it), and the receiver re-arms on it once deaf no
;     more. The decision is taken during the picture; the vblank part only
;     writes the hold byte of the slot it commits. The reach counts the
;     hold of the committed head. Off in NTSC, where it costs (measured);
;   - V is checked before the commit: outside 225 <= V < 259 (NTSC) or 309
;     (PAL) nothing is written and the table stays as it was (safe);
;   - $43x7 is written 16-bit, which also writes $43x8: the hardware reloads
;     $43x8 from $43x2/3 at the start of every frame for the enabled HDMA
;     channels (anomie-regs, "DMA and HDMA"), so nothing is lost.
;
; Sequence numbers are 16-bit and rebased (minus $4000, a multiple of 256)
; when they pass $8000; the receiver sees only their low 6 bits (tags), so a
; table holds at most 62 entries (the window stays under 64).
;
; RAM: everything in bank $7E above $2000 (the tables 3 x 3 x 376 bytes, the
; queue, the state): nothing in the C band below $2000. The routines set the
; data bank to $7E; registers are written with long addresses.
;
; Calling convention (cc65816): arguments pushed left to right, 2 bytes for
; an integer, 4 for a pointer. tcc__r0 and the tcc__lf block are a callee's
; scratch (compiler/ABI.md). The vblank part runs on whatever direct page it
; is called with: the NMI's own page, or the main one.
;==============================================================================

.ifdef SA1
.include "memmap_sa1.inc"
.else
.ifdef HIROM
.include "memmap_hirom.inc"
.else
.include "memmap.inc"
.endif
.endif

.IFNDEF APUSTREAM_QN
.DEFINE QN    64                ; queue capacity (power of two; = APUSTREAM_QUEUE_MAX)
.ELSE
.DEFINE QN    APUSTREAM_QN      ; a test build's other capacity (devtools/apustreambench)
.ENDIF
.DEFINE TB    376               ; bytes of one table region per channel: 62 slots + terminator
.DEFINE SZ    6                 ; bytes of a slot per channel
.DEFINE HL    2                 ; lines a header is held (2 measured; 3 cost)
.DEFINE HMAX  127               ; the longest head hold: a non-repeat count byte is
                                ; $01-$80, 1 to 128 lines; $80 has bit 7, the repeat
                                ; flag, set and reads as 128 lines without repeat
                                ; only by the counter's decrement (anomie-regs,
                                ; snesdev wiki); 127 keeps off that edge
.IFNDEF APUSTREAM_HK            ; (a test build gives other values: devtools/apustreambench)
.DEFINE HK    16                ; alive commits in a row before the head hold steps down,
.ELSE
.DEFINE HK    APUSTREAM_HK
.ENDIF
.IFNDEF APUSTREAM_HSTEP
.DEFINE HSTEP 8                 ; by this many lines
.ELSE
.DEFINE HSTEP APUSTREAM_HSTEP
.ENDIF
.IFNDEF APUSTREAM_HNTSC
.DEFINE HNTSC 0                 ; 1: the head hold in NTSC too (it costs there: measured)
.ELSE
.DEFINE HNTSC APUSTREAM_HNTSC
.ENDIF
.DEFINE RL    240               ; lines HDMA may run: the reach
.DEFINE SPIN  $FFFF             ; polls of a handshake step before giving up

.IFNDEF APUSTREAM_SEQ0
.DEFINE APUSTREAM_SEQ0 0        ; first sequence number, a multiple of 64: the receiver starts on tag 0 (a test moves it near the rebase)
.ENDIF

; scratch (direct page)
.DEFINE v_tmp   tcc__lf+0
.DEFINE v_o     tcc__lf+2
.DEFINE v_s     tcc__lf+4
.DEFINE v_as    tcc__lf+6
.DEFINE v_row   tcc__lf+8
.DEFINE v_cpl   tcc__lf+10
.DEFINE v_bb    tcc__lf+12
.DEFINE v_j     tcc__lf+14
.DEFINE v_bank  tcc__lf+16
.DEFINE v_R     tcc__lf+18
.DEFINE v_lim   tcc__lf+20
.DEFINE v_lines tcc__lf+22
.DEFINE v_ty    tcc__lf+24
.DEFINE v_tyl   tcc__lf+26
.DEFINE v_bk    tcc__lf+28
.DEFINE v_seq   tcc__lf+30
.DEFINE v_wb    tcc__lf+32
.DEFINE v_n     tcc__lf+34
.DEFINE v_t2    tcc__lf+36

.RAMSECTION ".apustream_tables" BANK $7E SLOT 2
    as_t1:      dsb 3*TB        ; pairs channel, three regions
    as_t2:      dsb 3*TB        ; singles channel
    as_t3:      dsb 3*TB        ; number channel
    as_bk:      dsb 3*128       ; slot -> queue slot, per region (62 used of 64)
    as_hist:    dsb 512         ; seq & 255 -> queue slot (QN: the empty entry)
.ENDS

.RAMSECTION ".apustream_queue" BANK $7E SLOT 2
    as_qhdr:    dsb 2*QN        ; header record address (bank: as_qbank)
    as_qsrc:    dsb 2*QN        ; data address
    as_qs2:     dsb 2*QN        ; data + 2m: the singles
    as_qrows:   dsb 2*QN        ; m
    as_qthr:    dsb 2*QN        ; tick guard
    as_qbank:   dsb 2*QN        ; ROM bank of header and data
    as_qseq:    dsb 2*QN        ; seq it was committed with ($FFFF: none yet)
    as_qtkt:    dsb 2*QN        ; the ticket apuStreamPush returned
    as_qdone:   dsb QN          ; 0 pending, 1 done, 2 in the window (build only)
.ENDS

.RAMSECTION ".apustream_state" BANK $7E SLOT 2
    as_on:      dsb 2           ; 1 between apuStreamInit and apuStreamStop
    as_hen:     dsb 2           ; HDMA switched on (at the first commit)
    as_mask:    dsb 2           ; HDMAEN bits of the three channels
    co_p:       dsb 2           ; channel register offsets (channel * 16)
    co_s:       dsb 2
    co_n:       dsb 2
    q_head:     dsb 2
    q_count:    dsb 2
    as_pend:    dsb 2           ; entries pushed and not done
    as_tnext:   dsb 2           ; next ticket
    as_bytes:   dsb 4           ; bytes of the entries done
    as_commits: dsb 2
    as_bad:     dsb 2
    as_abort:   dsb 2
    as_empty:   dsb 2
    ticks:      dsb 2
    vlim:       dsb 2
    cur_s:      dsb 2           ; the window of seqs the acknowledge may name
    cur_n:      dsb 2
    a_s:        dsb 2           ; the committed acknowledge
    a_cpl:      dsb 2
    g_c:        dsb 2           ; first seq of the committed table
    g_cs:       dsb 2           ; acknowledged seq at the commit
    g_r:        dsb 2           ; its resume row
    g_mk:       dsb 2           ; marking done up to here
    g_ready:    dsb 2           ; 1: the next B and F are built
    g_cb:       dsb 2           ; region committed: 0 / 2 / 4
    buf:        dsb 2
    fbuf:       dsb 2
    fstart:     dsb 2           ; first seq of F ($FFFF: no F)
    b0:         dsb 6           ; per region: first seq,
    bend:       dsb 6           ; end seq,
    bbank:      dsb 6           ; bank byte for $43x7,
    bbase:      dsb 6           ; byte offset of the region in a table,
    bkbase:     dsb 6           ; byte offset in as_bk
    h_good:     dsb 2           ; the hold before the last step down (0: none)
    h_alv:      dsb 2           ; alive commits since the last step
    h_lo:       dsb 2           ; the last hold seen dead
    h_pg:       dsb 2           ; the last commit's head hold
    h_pc:       dsb 2           ; the last commit's g_c,
    h_pr:       dsb 2           ; g_r,
    h_pf:       dsb 2           ; and 1 if its table held seq g_c
    h_hold:     dsb 2           ; lines the next commit's head slot holds its header
    g_hold:     dsb 2           ; the head hold of the committed table
    as_held:    dsb 2           ; commits whose head slot held its header longer (tests)
.ENDS


;------------------------------------------------------------------------------
; The row numbers, read by the number channel: 0..62 (data rows), then the
; header codes $80..$FF (header of seq s: as_seq63 + 63 + (s & 63)).
;------------------------------------------------------------------------------
.SECTION ".apustream_seq" SUPERFREE
as_seq63:
    .REPT 63 INDEX i
    .db i
    .ENDR
    .REPT 128 INDEX i
    .db $80 + i
    .ENDR
.ENDS

;------------------------------------------------------------------------------
; The stock receiver, assembled by the lib build (apustream_recv.spc700.asm).
; apuStreamLoadReceiver() (apustream.c) uploads it to APU RAM $0200.
;------------------------------------------------------------------------------
.SECTION ".apustream_recv" SUPERFREE
apustream_recv:
    .incbin "apustream_recv.spc700.bin"
apustream_recv_end:
.ENDS

.MACRO AS_ENTER                 ; php, phb, 16-bit, DBR = $7E
    php
    phb
    rep #$30
    .ACCU 16
    .INDEX 16
    pea $7E7E
    plb
    plb
.ENDM

.MACRO AS_READ_V                ; A (16-bit) = the V counter
    sep #$20
    .ACCU 8
    lda.l $00213F               ; reset the OPVCT read flip-flop
    lda.l $002137               ; latch H/V
    lda.l $00213D
    xba
    lda.l $00213D
    and #1
    xba
    rep #$20
    .ACCU 16
.ENDM

.SECTION ".text.apustream" SUPERFREE

;------------------------------------------------------------------------------
; u16 apuStreamInit(const ApuStreamConfig *config)
;------------------------------------------------------------------------------
; Stack after php + phb: config at 6,s (low 16) and 8,s (bank).
; Returns 0, or: 1 channels refused, 2 / 4 / 8 a handshake step unanswered.
;------------------------------------------------------------------------------
apuStreamInit:
    php
    phb
    rep #$30
    .ACCU 16
    .INDEX 16
    lda 6,s                     ; config
    sta.b tcc__r0
    lda 8,s                     ; config bank
    sta.b tcc__r0+2
    pea $7E7E
    plb
    plb
    stz.w as_on
    ; ---- channels: 1..6, pairs and singles different, both below the number
    ldy #0
    lda [tcc__r0],y
    and #$00FF
    sta v_j                     ; pairs
    iny
    lda [tcc__r0],y
    and #$00FF
    sta v_n                     ; singles
    iny
    lda [tcc__r0],y
    and #$00FF
    sta v_seq                   ; number
    ldx #v_j
    jsr @chk
    bcs @refuse
    ldx #v_n
    jsr @chk
    bcs @refuse
    ldx #v_seq
    jsr @chk
    bcs @refuse
    lda v_j
    cmp v_n
    beq @refuse
    cmp v_seq
    bcs @refuse
    lda v_n
    cmp v_seq
    bcc @chok
@refuse:
    lda #1
    jmp @ret
@chk:                           ; X = dp address of a channel: C = 1 if 0, 7 or more
    lda $00,x
    beq +
    cmp #7
    rts
+   sec
    rts
@chok:
    lda #0
    sta v_bank                  ; HDMAEN bits
    lda v_j
    jsr @bit
    asl a
    asl a
    asl a
    asl a
    sta.w co_p
    lda v_n
    jsr @bit
    asl a
    asl a
    asl a
    asl a
    sta.w co_s
    lda v_seq
    jsr @bit
    asl a
    asl a
    asl a
    asl a
    sta.w co_n
    lda v_bank
    sta.w as_mask
    bra @hs
@bit:                           ; A = channel: v_bank |= 1 << A; A kept
    pha
    tax
    lda #1
-   dex
    bmi +
    asl a
    bra -
+   ora v_bank
    sta v_bank
    pla
    rts
@hs:
    ; ---- handshake with the receiver (see apustream_recv.spc700.asm)
    sep #$20
    .ACCU 8
    ldx #SPIN
-   lda.l $002140
    cmp #$A5
    beq +
    dex
    bne -
    rep #$20
    .ACCU 16
    lda #2
    jmp @ret
+
    .ACCU 8
    rep #$20
    .ACCU 16
    ldy #4
    lda [tcc__r0],y             ; config->tickWork
    sta.l $002141               ; ports 1 and 2
    sep #$20
    .ACCU 8
    lda #1
    sta.l $002140               ; starts the receiver's timer
    ldx #SPIN
-   lda.l $002141
    cmp #$5A
    beq +
    dex
    bne -
    rep #$20
    .ACCU 16
    lda #4
    jmp @ret
+
    .ACCU 8
    lda #2
    sta.l $002140
    ldx #SPIN
-   lda.l $002141
    beq +
    dex
    bne -
    rep #$20
    .ACCU 16
    lda #8
    jmp @ret
+
    .ACCU 8
    ; ---- the three channels: indirect, tables in bank $7E
    ldx.w co_p
    lda #$41                    ; indirect, mode 1 (two registers)
    sta.l $004300,x
    lda #$40                    ; $2140-41
    sta.l $004301,x
    lda #$7E
    sta.l $004304,x
    ldx.w co_s
    lda #$40                    ; indirect, mode 0
    sta.l $004300,x
    lda #$42
    sta.l $004301,x
    lda #$7E
    sta.l $004304,x
    ldx.w co_n
    lda #$40
    sta.l $004300,x
    lda #$43
    sta.l $004301,x
    lda #$7E
    sta.l $004304,x
    lda #:as_seq63
    sta.l $004307,x             ; the numbers' bank, for good
    lda.l $00213F
    and #$10                    ; 1 = PAL
    rep #$20
    .ACCU 16
    beq +
    lda #309
    bra ++
+   lda #259
++  sta.w vlim
    ; ---- the state: as if seq SEQ0 (an empty entry) were committed in region 2
    stz.w q_head
    stz.w q_count
    stz.w as_pend
    stz.w as_bytes
    stz.w as_bytes+2
    stz.w as_commits
    stz.w as_bad
    stz.w as_abort
    stz.w as_empty
    stz.w as_hen
    stz.w ticks
    stz.w as_tnext
    lda #0
    sta.w bbase
    sta.w bkbase
    stz.w a_cpl
    stz.w g_r
    stz.w g_ready
    stz.w buf
    lda #TB
    sta.w bbase+2
    lda #2*TB
    sta.w bbase+4
    lda #128
    sta.w bkbase+2
    lda #256
    sta.w bkbase+4
    lda #2
    sta.w g_cb
    stz.w h_good
    stz.w h_alv
    stz.w as_held
    lda #HL
    sta.w h_lo
    sta.w h_pg
    stz.w h_pf
    lda #HL
    sta.w h_hold
    sta.w g_hold
    lda #$FFFF
    sta.w h_pc
    sta.w fstart
    ldx #0
-   sta.w as_qseq,x             ; no slot committed
    inx
    inx
    cpx #2*QN
    bcc -
    lda #APUSTREAM_SEQ0
    sta.w cur_s
    sta.w a_s
    sta.w g_cs
    sta.w g_mk
    and #$00FF
    asl a
    tax
    lda #QN
    sta.w as_hist,x
    lda #APUSTREAM_SEQ0+1
    sta.w g_c
    sta.w b0+2
    sta.w bend+2
    lda #1
    sta.w cur_n
    sta.w as_on
    jsl apuStreamUpdate         ; the first B and F, from this empty state
    ; ---- the channels on now, from the main thread, on an empty table: the
    ; terminator of region 2, the one the state says is displayed (b0 = bend,
    ; never written while displayed). The first commit repoints them; the
    ; vblank part never touches HDMAEN nor hdma_enabled_state.
    sep #$20
    .ACCU 8
    lda #0
    sta.w as_t1+2*TB
    sta.w as_t2+2*TB
    sta.w as_t3+2*TB
    rep #$20
    .ACCU 16
    lda #(as_t1 & $FFFF)+2*TB
    ldx.w co_p
    sta.l $004302,x
    lda #(as_t2 & $FFFF)+2*TB
    ldx.w co_s
    sta.l $004302,x
    lda #(as_t3 & $FFFF)+2*TB
    ldx.w co_n
    sta.l $004302,x
    sep #$20
    .ACCU 8
    ; ...in a vblank, so that HDMA initialises them at the top of the next
    ; frame: switched on in the picture, a channel runs from whatever its
    ; registers held (seen on luna: in NTSC the stream never started)
-   lda.l $004212               ; out of a vblank we may be at the end of
    bmi -
-   lda.l $004212               ; then the next one begins
    bpl -
    lda.l hdma_enabled_state    ; as hdmaEnableMask() does it, from the main thread
    ora.w as_mask
    sta.l hdma_enabled_state
    sta.l $00420C
    rep #$20
    .ACCU 16
    lda #1
    sta.w as_hen
    lda #0
@ret:
    rep #$30
    .ACCU 16
    .INDEX 16
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; void apuStreamVblank(void)
;------------------------------------------------------------------------------
apuStreamVblank:
    AS_ENTER
    lda.w as_on
    bne +
    jmp @ret
+   lda.w g_ready               ; the next buffer is not built (active part late): frozen
    bne +
    jmp @ret
+   sep #$20
    .ACCU 8
    lda.l $002143               ; the code first: the receiver writes the row
    xba                         ; (0) before the code when it opens an entry
    lda.l $002140
    rep #$20
    .ACCU 16
    pha
    and #$00FF
    sta v_row
    pla
    xba
    and #$00FF
    cmp #$80
    bcs +
    jmp @bad
+   sbc.w cur_s                 ; C = 1 (cmp)
    and #63
    cmp.w cur_n
    bcc +
    jmp @bad
+   adc.w cur_s                 ; C = 0
    sta v_as
    and #$00FF
    asl a
    tax
    lda.w as_hist,x
    cmp #QN
    bcs @cpl
    asl a
    tax                         ; X = 2k, kept for the patch
    lda v_row
    cmp.w as_qrows,x
    bcc @inc
@cpl:
    lda #1
    sta v_cpl
    lda v_as
    inc a
    bra @have
@inc:
    stz v_cpl
    lda v_as
@have:
    sta v_s                     ; c: the first seq of the next table
    ldy.w buf                   ; 0 / 2 / 4
    cmp.w fstart
    bne +
    ldy.w fbuf                  ; c = R+1 and F prepared
+   sty v_bb
    sec
    sbc.w b0,y
    sta v_tmp                   ; the slot: 0 .. bend - b0 (bend: the terminator,
    lda.w bend,y                ; an empty table); anything else is a state the
    sec                         ; design rules out, and committing it would point
    sbc.w b0,y                  ; HDMA outside the region: commit nothing
    cmp v_tmp
    bcs +
    jmp @abort
+   lda v_tmp
    asl a                       ; C = 0 (n <= 62)
    adc v_tmp
    asl a                       ; 6n
    adc.w bbase,y
    sta v_o
    sei                         ; from V read to the last $43x2/$43x7 write: an
                                ; IRQ here could push the writes past V = 0
                                ; (the plp of @ret gives I back)
    AS_READ_V                   ; commit inside the vblank only
    cmp #225
    bcc @abj
    cmp.w vlim
    bcc @vok
@abj:
    jmp @abort
@vok:
    lda v_cpl
    bne @cplc
    ldy v_o                     ; resume at row v_row: the rows record of the slot
    lda.w as_qrows,x
    sec
    sbc v_row
    ora #$80
    sta.w as_t1+3,y             ; 16-bit: +4 is rewritten just after
    sta.w as_t2+3,y
    sta.w as_t3+3,y
    lda v_row
    asl a
    adc.w as_qsrc,x             ; C = 0
    sta.w as_t1+4,y
    lda.w as_qs2,x
    clc
    adc v_row
    sta.w as_t2+4,y
    lda v_row
    clc
    adc #(as_seq63 & $FFFF)
    sta.w as_t3+4,y
    lda v_row
    bra @nop
@cplc:
    lda #0
@nop:
    sta.w g_r
    lda.w h_hold                ; the head slot holds its header h_hold lines
    sta.w g_hold                ; (HL, as add wrote it, unless the last
    cmp #HL                     ; pictures received nothing)
    beq ++
    ldy v_bb
    lda.w bend,y
    sec
    sbc.w b0,y
    cmp v_tmp
    beq ++                      ; never over the terminator (an empty table)
    lda.w h_hold
    ldy v_o
    sep #$20
    .ACCU 8
    sta.w as_t1,y
    sta.w as_t2,y
    sta.w as_t3,y
    rep #$20
    .ACCU 16
++  lda v_o
    clc
    adc #(as_t1 & $FFFF)
    ldx.w co_p
    sta.l $004302,x
    adc #(as_t2 - as_t1)        ; C = 0: no carry out of these sums
    ldx.w co_s
    sta.l $004302,x
    adc #(as_t3 - as_t2)
    ldx.w co_n
    sta.l $004302,x
    ldy v_bb
    lda.w bbank,y
    ldx.w co_p
    sta.l $004307,x             ; 16-bit: $43x8 too, reloaded from $43x2 at the HDMA init
    ldx.w co_s
    sta.l $004307,x
    lda v_s
    sta.w g_c
    lda v_as
    sta.w g_cs
    sta.w a_s
    lda v_cpl
    sta.w a_cpl
    sty.w g_cb                  ; the two other regions are free for the next B and F
    stz.w g_ready               ; = committed: the active part builds the next B and F
    bra @ret
@bad:
    inc.w as_bad
    bra @ret
@abort:
    inc.w as_abort
@ret:
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; void apuStreamUpdate(void)
;------------------------------------------------------------------------------
apuStreamUpdate:
    AS_ENTER
    lda.w as_on
    beq +
    lda.w g_ready               ; 1: no commit since the last build
    beq ++
+   jmp @ret
++  lda.w g_cs
    cmp #$8000
    bcc +
    jsr rebase
+   lda.w g_mk                  ; every seq before the acknowledged one is complete
    sta v_j
@mk:
    lda v_j
    cmp.w a_s
    bcs @mkd
    jsr mark
    inc v_j
    bra @mk
@mkd:
    lda.w a_cpl
    beq +
    lda.w a_s
    jsr mark
    lda.w a_s
    inc a
    cmp v_j
    bcc +
    sta v_j
+   lda v_j
    sta.w g_mk
    ldx.w q_head               ; free the done entries at the head of the queue,
@lo:                            ; once their seq is below the acknowledged one: the
    lda.w q_count               ; vblank part may look up g_cs (hist -> slot) again
    beq @lod
    sep #$20
    .ACCU 8
    lda.w as_qdone,x
    rep #$20
    .ACCU 16
    and #$00FF
    beq @lod
    txa
    asl a
    tay
    lda.w as_qseq,y
    cmp.w g_cs
    bcs @lod
    dec.w q_count
    inx
    txa
    and #QN-1
    tax
    bra @lo
@lod:
    stx.w q_head
    inc.w as_commits
    ; ---- the committed table's slot -> entry map, into hist and as_qseq, from
    ; the acknowledged seq on: the seqs before it map to the same entries since
    ; their first commit (a window is copied as it is), and their slots may
    ; already hold new entries
    ldy.w g_cb
    lda.w b0,y
    sta v_j
    lda.w bend,y
    sta v_lim
    lda.w g_cs
    sec
    sbc v_j
    bcc +
    sta v_j                     ; v_j = g_cs - b0 slots to skip
    asl a
    adc.w bkbase,y              ; C = 0
    sta v_bk
    lda.w g_cs
    sta v_j
    bra ++
+   lda.w bkbase,y
    sta v_bk
++
-   lda v_j
    cmp v_lim
    bcs +
    and #$00FF
    asl a
    tax
    ldy v_bk
    lda.w as_bk,y
    sta.w as_hist,x
    iny
    iny
    sty v_bk
    asl a
    tax
    lda v_j
    sta.w as_qseq,x
    inc v_j
    bra -
+   lda v_lim
    cmp.w g_c                   ; diagnostic: the table committed is empty
    bne +
    lda.w q_count
    beq +
    inc.w as_empty
+
    ; ---- the head hold. The last picture received nothing when this commit
    ; resumes where the one before did (same g_c, same g_r) and that table
    ; held seq g_c: the receiver's tick fell just before line 0 and its
    ; deafness covered the 2-line header, the receiver stayed disarmed all
    ; picture. In PAL a 50 Hz tick against a 50.007 Hz frame drifts about a
    ; third of a line a frame, and that lasted up to 300 pictures in a row
    ; (measured on luna). Then the head slot of the next commits holds its
    ; header longer (h_hold lines, written by the vblank part) and the
    ; receiver re-arms on it once deaf no more. A verdict judges the picture
    ; before the last commit, whose hold was decided one commit earlier still:
    ; two commits of lag. A dead verdict: back to the hold before the last
    ; step down if it is longer, else 4 times the hold given now, so the holds
    ; shown go 2, 2, 8, 32, 127 a picture apart, each decided before the
    ; verdict on the one before. Escalating from the hold that failed (one
    ; level every two pictures, never overshooting) measured worse: runs of
    ; up to 6 empty pictures instead of 4, PAL means 48.1 and 68.4 frames
    ; against 47.1 and 65.6 (tick work 286 and 700, eight phases); the
    ; overshoot is undone by the halving below within a few pictures. Alive: far above the last hold seen dead (more than
    ; 2 HSTEP), the gap halves every 3 alive commits; near it, HSTEP lines
    ; down every HK, as the drift moves the deafness's overlap. Every line
    ; held is a row not carried: the hold must come back down (measured: a
    ; slow way down from 127 cost a third of the gain). In NTSC the tick
    ; moves about 52 lines a frame, a dead picture stays alone and a hold
    ; only costs rows (measured): off there unless HNTSC
.IF HNTSC == 0
    lda.w vlim
    cmp #309
    beq +
    jmp @hk                     ; NTSC: h_hold stays HL
+
.ENDIF
    lda.w h_pf                  ; the last table was empty: no news, and the
    bne +                       ; hold stays (a stream under the tick guard
    jmp @hk                     ; has empty tables between its entries)
+   lda.w g_c
    cmp.w h_pc
    bne @hal
    lda.w g_r
    cmp.w h_pr
    bne @hal
    stz.w h_alv                 ; dead: the hold of the picture judged (h_pg) failed
    lda.w h_pg
    sta.w h_lo
    lda.w h_good                ; a hold that received, longer than the one
    cmp.w h_hold                ; given now: back to it
    bcc +
    beq +
    stz.w h_good
    bra ++
+   lda.w h_hold                ; else 4 times the hold given now, at most HMAX
    asl a
    asl a
    cmp #HMAX
    bcc ++
    lda #HMAX
++  sta.w h_hold
    bra @hk
@hal:
    lda.w h_hold
    cmp #HL+1
    bcc @hk                     ; alive at HL: nothing to step
    inc.w h_alv
    sec
    sbc.w h_lo                  ; far above the last dead hold: halve the gap
    bcc @hsl                    ; after 3 alive commits (2 of them judge holds
    cmp #2*HSTEP+1              ; given before the last step); near it, HSTEP
    bcc @hsl                    ; lines down after HK
    lda.w h_alv
    cmp #3
    bcc @hk
    lda.w h_hold
    clc
    adc.w h_lo
    lsr a
    bra @hst
@hsl:
    lda.w h_alv
    cmp #HK
    bcc @hk
    lda.w h_hold
    sec
    sbc #HSTEP
    bcc +
@hst:
    cmp #HL
    bcs ++
+   lda #HL
++  ldx.w h_hold
    stx.w h_good
    sta.w h_hold
    stz.w h_alv
@hk:
    lda.w g_c
    sta.w h_pc
    lda.w g_r
    sta.w h_pr
    lda.w g_hold
    sta.w h_pg
    ldx #0
    lda v_lim
    cmp.w g_c
    beq +
    inx                         ; the committed table holds g_c (v_lim > g_c)
+   stx.w h_pf
    txa
    beq +
    lda.w g_hold                ; counted for the tests: the vblank part wrote
    cmp #HL+1                   ; a longer hold in a table that held g_c
    bcc +
    inc.w as_held
+
    ; ---- reach of the committed table: R = last seq starting before line RL.
    ; Its head slot (seq g_c) holds its header g_hold lines
    lda.w g_c
    sta v_j
    dec a
    sta v_R
    stz v_lines
@rl:
    lda v_j
    cmp v_lim
    bcs @rld
    lda v_lines
    cmp #RL
    bcs @rld
    lda v_j
    sta v_R
    and #$00FF
    asl a
    tax
    lda.w as_hist,x
    cmp #QN
    bcs @rn
    asl a
    tax
    lda.w as_qrows,x
    clc
    adc #HL
    adc v_lines
    sta v_lines
    lda v_j
    cmp.w g_c
    bne @rn
    lda v_lines
    sec
    sbc.w g_r
    clc
    adc.w g_hold
    sec
    sbc #HL
    sta v_lines
@rn:
    inc v_j
    bra @rl
@rld:
    lda.w g_cs
    sta.w cur_s
    lda v_R
    sec
    sbc.w g_cs
    inc a
    sta.w cur_n
-   lda.l $002141               ; ticks, for the guard, read now (twice: two ports)
    sta v_tmp
    lda.l $002141
    cmp v_tmp
    bne -
    sta.w ticks
    ; ---- build the next buffer: B and F in the two regions not displayed
    lda.w g_cb
    inc a
    inc a
    cmp #6
    bcc +
    lda #0
+   sta.w buf
    inc a
    inc a
    cmp #6
    bcc +
    lda #0
+   sta.w fbuf
    ldy.w buf
    jsr region
    lda.w g_c
    sta.w b0,y
    sta v_seq
    lda #$FFFF
    sta v_bank
@cp:                            ; the reachable seqs c..R, as they are
    lda v_seq
    cmp v_R
    beq +
    bcs @cpd
+   and #$00FF
    asl a
    tax
    lda.w as_hist,x
    cmp #QN
    bcs @cpn
    tax
    sep #$20
    .ACCU 8
    lda #2                      ; in the window: not a candidate for a new seq
    sta.w as_qdone,x
    rep #$20
    .ACCU 16
    txa
    asl a
    tax
    lda.w as_qbank,x
    sta v_bank
    jsr add
@cpn:
    inc v_seq
    bra @cp
@cpd:
    lda v_bank
    bpl +
    jsr fresh                   ; empty window: the bank of the oldest ready entry
+   lda v_bank
    sta v_wb
    jsr app
    jsr term
    ldy.w buf
    jsr meta
    lda #$FFFF                  ; F: a fresh table at R+1, taken if the ack is complete on R
    sta.w fstart
    sta v_bank
    jsr fresh
    lda v_R
    inc a
    cmp v_seq
    beq +                       ; no new seq in the next buffer: F (maybe empty)
    lda v_bank
    bmi @nof
    cmp v_wb
    beq @nof                    ; the oldest ready entry is in B's bank: no F
+   ldy.w fbuf
    jsr region
    lda v_R
    inc a
    sta v_seq
    sta.w b0,y
    sta.w fstart
    jsr app
    jsr term
    ldy.w fbuf
    jsr meta
@nof:
    ldx.w q_head                ; clear the window marks
    lda.w q_count
    sta v_n
-   lda v_n
    beq +
    sep #$20
    .ACCU 8
    lda.w as_qdone,x
    cmp #2
    bne ++
    lda #0
    sta.w as_qdone,x
++  rep #$20
    .ACCU 16
    inx
    txa
    and #QN-1
    tax
    dec v_n
    bra -
+   lda #1
    sta.w g_ready
@ret:
    plb
    plp
    rtl

; region: Y = region (0/2/4): v_ty, v_tyl, v_bk for a build there
region:
    .ACCU 16
    .INDEX 16
    lda.w bbase,y
    sta v_ty
    clc
    adc #TB-SZ-1
    sta v_tyl
    lda.w bkbase,y
    sta v_bk
    rts

; fresh: v_bank = bank of the first queued entry neither done nor in the
; window, if it is ready (else unchanged)
fresh:
    .ACCU 16
    .INDEX 16
    ldx.w q_head
    lda.w q_count
    sta v_n
-   lda v_n
    beq ++
    sep #$20
    .ACCU 8
    lda.w as_qdone,x
    rep #$20
    .ACCU 16
    and #$00FF
    beq +
    inx
    txa
    and #QN-1
    tax
    dec v_n
    bra -
+   txa
    asl a
    tax
    lda.w as_qthr,x             ; ready: (s16)(thr - ticks) <= 0
    sec
    sbc.w ticks
    beq +
    bpl ++
+   lda.w as_qbank,x
    sta v_bank
++  rts

; app: appends the ready entries of bank v_bank, in queue order, new seqs
; from v_seq, for RL lines; stops at the first one of that bank not ready
app:
    .ACCU 16
    .INDEX 16
    lda v_bank
    bpl +
    rts
+   stz v_lines
    ldx.w q_head
    lda.w q_count
    sta v_n
@al:
    lda v_n
    beq @ald
    lda v_lines
    cmp #RL
    bcs @ald
    lda v_ty
    cmp v_tyl
    bcs @ald
    stx v_j
    sep #$20
    .ACCU 8
    lda.w as_qdone,x
    rep #$20
    .ACCU 16
    and #$00FF
    bne @anx
    txa
    asl a
    tax
    lda.w as_qbank,x
    cmp v_bank
    bne @anx
    lda.w as_qthr,x
    sec
    sbc.w ticks
    beq +
    bpl @ald                    ; not ready yet: the bank's order is kept
+   lda.w as_qrows,x
    clc
    adc #HL
    adc v_lines
    sta v_lines
    jsr add
    inc v_seq
@anx:
    lda v_j
    inc a
    and #QN-1
    tax
    dec v_n
    bra @al
@ald:
    rts

; term: the terminator at v_ty
term:
    .ACCU 16
    .INDEX 16
    ldy v_ty
    sep #$20
    .ACCU 8
    lda #0
    sta.w as_t1,y
    sta.w as_t2,y
    sta.w as_t3,y
    rep #$20
    .ACCU 16
    rts

; meta: Y = region (0/2/4): its end seq and bank byte
meta:
    .ACCU 16
    .INDEX 16
    lda v_seq
    sta.w bend,y
    lda v_bank
    bpl +
    lda #0
+   sta.w bbank,y
    rts


; mark: A = seq; its entry is done, if it is still the one committed with it
mark:
    .ACCU 16
    .INDEX 16
    sta v_t2
    and #$00FF
    asl a
    tax
    lda.w as_hist,x
    cmp #QN
    bcs @no
    tax                         ; X = k
    asl a
    tay                         ; Y = 2k
    lda.w as_qseq,y
    cmp v_t2
    bne @no
    sep #$20
    .ACCU 8
    lda.w as_qdone,x
    cmp #1
    beq @no8
    lda #1
    sta.w as_qdone,x
    rep #$20
    .ACCU 16
    dec.w as_pend
    lda.w as_qrows,y            ; 3m bytes
    sta v_tmp
    asl a
    adc v_tmp
    clc
    adc.w as_bytes
    sta.w as_bytes
    bcc @no
    inc.w as_bytes+2
@no:
    rts
@no8:
    rep #$20
    .ACCU 16
    rts

; add: X = 2k, v_seq; writes the full slot of entry k (resume row 0) at
; v_ty, v_ty += SZ. 16-bit stores in increasing order: each one's high byte
; is rewritten by the next.
add:
    .ACCU 16
    .INDEX 16
    txa
    lsr a
    ldy v_bk
    sta.w as_bk,y
    iny
    iny
    sty v_bk
    ldy v_ty
    lda #HL
    sta.w as_t1,y
    sta.w as_t2,y
    sta.w as_t3,y
    lda.w as_qhdr,x
    sta.w as_t1+1,y
    inc a
    inc a
    sta.w as_t2+1,y
    lda v_seq
    and #63
    clc
    adc #((as_seq63 + 63) & $FFFF)
    sta.w as_t3+1,y
    lda.w as_qrows,x
    ora #$80
    sta.w as_t1+3,y
    sta.w as_t2+3,y
    sta.w as_t3+3,y
    lda.w as_qsrc,x
    sta.w as_t1+4,y
    lda.w as_qs2,x
    sta.w as_t2+4,y
    lda #(as_seq63 & $FFFF)
    sta.w as_t3+4,y
    tya
    clc
    adc #SZ
    sta v_ty
    rts

; rebase: every live sequence number minus $4000 (tags and hist index keep)
rebase:
    .ACCU 16
    .INDEX 16
    lda.w cur_s
    jsr @sub
    sta.w cur_s
    lda.w a_s
    jsr @sub
    sta.w a_s
    lda.w g_c
    jsr @sub
    sta.w g_c
    lda.w g_cs
    jsr @sub
    sta.w g_cs
    lda.w g_mk
    jsr @sub
    sta.w g_mk
    lda.w h_pc
    cmp #$FFFF
    beq +
    jsr @sub
    sta.w h_pc
+   ldx #0
-   lda.w b0,x
    jsr @sub
    sta.w b0,x
    lda.w bend,x
    jsr @sub
    sta.w bend,x
    inx
    inx
    cpx #6
    bcc -
    lda.w fstart
    cmp #$FFFF
    beq +
    jsr @sub
    sta.w fstart
+   ldx #0
-   lda.w as_qseq,x
    cmp #$FFFF
    beq +
    jsr @sub
    sta.w as_qseq,x
+   inx
    inx
    cpx #2*QN
    bcc -
    rts
@sub:                           ; A - $4000, 0 for a stale value below it
    sec
    sbc #$4000
    bcs +
    lda #0
+   rts

;------------------------------------------------------------------------------
; u16 apuStreamPush(const ApuStreamEntry *entry, u16 tick)
;------------------------------------------------------------------------------
; Stack after php + phb: tick at 6,s, entry at 8,s (low 16) and 10,s (bank).
; Returns the entry's ticket (never 0), or 0: queue full or rows not 1..63.
;------------------------------------------------------------------------------
apuStreamPush:
    php
    phb
    rep #$30
    .ACCU 16
    .INDEX 16
    lda 8,s                     ; entry
    sta.b tcc__r0
    lda 10,s                    ; entry bank
    sta.b tcc__r0+2
    pea $7E7E
    plb
    plb
    ldy #5
    lda [tcc__r0],y             ; rows
    and #$00FF
    beq @full
    cmp #64
    bcs @full
    lda.w q_count
    cmp #QN
    bcc +
@full:
    lda #0
    bra @ret
+   clc
    adc.w q_head
    and #QN-1
    tax
    sep #$20
    .ACCU 8
    lda #0
    sta.w as_qdone,x
    rep #$20
    .ACCU 16
    txa
    asl a
    tax
    ldy #0
    lda [tcc__r0],y             ; header
    sta.w as_qhdr,x
    ldy #2
    lda [tcc__r0],y             ; data
    sta.w as_qsrc,x
    ldy #4
    lda [tcc__r0],y             ; bank (low), rows (high)
    pha
    and #$00FF
    sta.w as_qbank,x
    pla
    xba
    and #$00FF
    sta.w as_qrows,x
    asl a
    clc
    adc.w as_qsrc,x
    sta.w as_qs2,x
    lda 6,s                     ; tick
    sta.w as_qthr,x
    lda #$FFFF
    sta.w as_qseq,x
    lda.w as_tnext              ; ticket = a multiple of QN, never 0, + the slot:
    clc                         ; apuStreamDone() finds the slot from the ticket
    adc #QN
    bne +
    lda #QN
+   sta.w as_tnext
    sta v_tmp
    txa
    lsr a
    ora v_tmp
    sta.w as_qtkt,x
    pha
    inc.w q_count              ; last: the build sees the entry whole
    inc.w as_pend
    pla
@ret:
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; u16 apuStreamDone(u16 ticket): 1 when the entry of this ticket is stored
;------------------------------------------------------------------------------
apuStreamDone:
    php
    phb
    rep #$30
    .ACCU 16
    .INDEX 16
    lda 6,s                     ; ticket
    pea $7E7E
    plb
    plb
    sta v_tmp
    and #QN-1
    tay
    asl a
    tax
    lda.w as_qtkt,x
    cmp v_tmp
    bne @yes                    ; the slot holds a later entry: this one was done
    lda.w as_qdone,y
    and #$00FF
    cmp #1
    beq @yes
    lda #0
    bra @ret
@yes:
    lda #1
@ret:
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; Small readers
;------------------------------------------------------------------------------
apuStreamPending:
    AS_ENTER
    lda.w as_pend
    plb
    plp
    rtl

apuStreamFree:
    AS_ENTER
    lda #QN
    sec
    sbc.w q_count
    plb
    plp
    rtl

apuStreamTicks:
    AS_ENTER
    lda.w ticks
    plb
    plp
    rtl

; u32 apuStreamBytes(void): low half in A, high half in tcc__retval_hi
apuStreamBytes:
    AS_ENTER
    lda.w as_bytes+2
    sta.b tcc__retval_hi
    lda.w as_bytes
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; void apuStreamGetStats(ApuStreamStats *out)
;------------------------------------------------------------------------------
; Stack after php + phb: out at 6,s (low 16) and 8,s (bank).
;------------------------------------------------------------------------------
apuStreamGetStats:
    php
    phb
    rep #$30
    .ACCU 16
    .INDEX 16
    lda 6,s                     ; out
    sta.b tcc__r0
    lda 8,s                     ; out bank
    sta.b tcc__r0+2
    pea $7E7E
    plb
    plb
    lda.w as_commits
    ldy #0
    sta [tcc__r0],y
    lda.w as_bad
    ldy #2
    sta [tcc__r0],y
    lda.w as_abort
    ldy #4
    sta [tcc__r0],y
    lda.w as_empty
    ldy #6
    sta [tcc__r0],y
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; void apuStreamStop(void): the three channels off; the stream ends. From the
; main thread only: it updates hdma_enabled_state as hdmaDisableMask() does,
; and an NMI that did it between such a read and write would be undone
;------------------------------------------------------------------------------
apuStreamStop:
    AS_ENTER
    stz.w as_on
    lda.w as_hen
    beq +
    stz.w as_hen
    sep #$20
    .ACCU 8
    lda.w as_mask
    eor #$FF
    and.l hdma_enabled_state
    sta.l hdma_enabled_state
    sta.l $00420C
    rep #$20
    .ACCU 16
+   plb
    plp
    rtl

.ENDS
