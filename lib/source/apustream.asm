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
;   - the re-arm hold (NTSC): the tick moves about 52 lines a frame, and
;     once its deafness has cost the receiver the header in flight, nothing
;     more is heard in that picture. Update reads where each picture stopped
;     (as_ln: the first line of every slot), fits the tick's period and
;     phase from those stops on frame_count, predicts the tick's line in the
;     next picture, and the vblank part holds the header of the slot on the
;     ports at that line from RE lines before it to RLATE lines after its
;     predicted end (rm_d lines of deafness, widened by RDUP on an ambiguous
;     stop). On the committed slot it is only written longer than the head
;     hold, which the reach counts (a shorter one corrupts: measured). Off
;     in PAL (RPAL), where it measured no gain;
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
; RAM: everything in one WRAM bank, APUSTREAM_BANK (the tables 3 x 3 x 376
; bytes, the queue, the state): $7E above $2000 by default, nothing in the C
; band below $2000. The library also ships this module assembled with
; APUSTREAM_BANK = $7F (lib/build/<flavour>/bank7f/apustream-asm.o), which a
; project links with APUSTREAM_BANK := 7F (make/common.mk); there it takes
; SLOT 3, the whole bank, like a project's own $7F buffers (far_ram.md), so
; the linker keeps them apart. The routines set the data bank to
; APUSTREAM_BANK; registers are written with long addresses.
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
.IFNDEF APUSTREAM_RE              ; the re-arm hold (NTSC), test builds give other values:
.DEFINE RE    3                 ; lines it starts before the predicted tick,
.ELSE
.DEFINE RE    APUSTREAM_RE
.ENDIF
.IFNDEF APUSTREAM_RLATE
.DEFINE RLATE 3                 ; lines it lasts after the predicted end of deafness
.ELSE
.DEFINE RLATE APUSTREAM_RLATE
.ENDIF
.IFNDEF APUSTREAM_RDUP
.DEFINE RDUP  2                 ; lines added to the deafness estimate when a hold failed
.ELSE
.DEFINE RDUP  APUSTREAM_RDUP
.ENDIF
.IFNDEF APUSTREAM_RPAL
.DEFINE RPAL  0                 ; 1: the re-arm hold in PAL too
.ELSE
.DEFINE RPAL  APUSTREAM_RPAL
.ENDIF
.IFNDEF APUSTREAM_RNTSC
.DEFINE RNTSC 1                 ; 0: no re-arm hold in NTSC (the module before it)
.ELSE
.DEFINE RNTSC APUSTREAM_RNTSC
.ENDIF
.DEFINE SPIN  $FFFF             ; polls of a handshake step before giving up
.DEFINE OQN   8                 ; orders the queue holds (power of two; = APUSTREAM_ORDERS_MAX)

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
.DEFINE v_ln    tcc__lf+38

.IFNDEF APUSTREAM_BANK
.DEFINE APUSTREAM_BANK $7E
.ENDIF
.IF APUSTREAM_BANK == $7E
.DEFINE AS_SLOT 2
.ELIF APUSTREAM_BANK == $7F
.DEFINE AS_SLOT 3
.ELSE
.FAIL "APUSTREAM_BANK must be $7E or $7F"
.ENDIF
.DEFINE AS_DBR APUSTREAM_BANK * $101   ; pea AS_DBR, plb, plb: DBR = the bank

.RAMSECTION ".apustream_tables" BANK APUSTREAM_BANK SLOT AS_SLOT
    as_t1:      dsb 3*TB        ; pairs channel, three regions
    as_t2:      dsb 3*TB        ; singles channel
    as_t3:      dsb 3*TB        ; number channel
    as_bk:      dsb 3*128       ; slot -> queue slot, per region (62 used of 64)
    as_ln:      dsb 3*128       ; slot -> its first line from the region's first slot
                                ; (headers HL, rows whole; the terminator's: the total)
    as_hist:    dsb 512         ; seq & 255 -> queue slot (QN: the empty entry)
    as_empty0:  dsb 1           ; 0: an empty table (a frame that leaves an order on the ports)
.ENDS

.RAMSECTION ".apustream_queue" BANK APUSTREAM_BANK SLOT AS_SLOT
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

.RAMSECTION ".apustream_state" BANK APUSTREAM_BANK SLOT AS_SLOT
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
    ; the re-arm hold (NTSC): the tick model, the hold planned, the commits
    rm_p:       dsb 2           ; tick period, 1/16 lines (0: not known)
    rm_d:       dsb 2           ; lines of deafness a tick (learnt upwards)
    rm_f:       dsb 2           ; model: the next tick is rm_t (1/16 lines, signed) from
    rm_t:       dsb 2           ; the top of picture rm_f (a frame_count)
    rm_of:      dsb 2           ; the last tick seen: picture ($FFFF: none),
    rm_ot:      dsb 2           ; line (1/16),
    rm_otk:     dsb 2           ; tick count's low byte after it
    rm_go:      dsb 2           ; 1: a hold is planned for the commit of frame w_f
    w_f:        dsb 2
    w_t:        dsb 2           ; the tick predicted in that picture (1/16 lines, signed)
    w_from:     dsb 2           ; the hold's slot starts at or before this line (signed),
    w_wake:     dsb 2           ; its header is held up to this line,
    w_lim:      dsb 2           ; and for fewer lines than this
    w_hi:       dsb 2           ; the vblank part's search: its upper bound
    g_fc:       dsb 2           ; the commit: its frame, the tick count's low byte,
    g_tk:       dsb 2
    g_hs:       dsb 2           ; the seq whose header it holds ($FFFF: none),
    g_hc:       dsb 2           ; for so many lines
    p_c:        dsb 2           ; the commit before: g_c ($FFFF: none), g_r, g_cb,
    p_r:        dsb 2
    p_cb:       dsb 2
    p_fc:       dsb 2           ; g_fc, g_tk, g_hs, g_hc,
    p_tk:       dsb 2
    p_hs:       dsb 2
    p_hc:       dsb 2
    p_tp:       dsb 2           ; and the tick predicted for its picture ($8000: none)
    as_rmh:     dsb 2           ; commits that held a header for a re-arm (tests)
    as_rmf:     dsb 2           ; holds that failed (the receiver woke after them; tests)
    as_l16:     dsb 2           ; a frame's lines, 1/16 (262 or 312)
    f_ok:       dsb 2           ; 1: Update found the hold for a commit of B at seq f_c,
    f_c:        dsb 2           ; resume row f_rlo..f_rhi: the slot at table offset
    f_rlo:      dsb 2           ; f_off (seq f_seq) holds its header f_k0 + row lines
    f_rhi:      dsb 2
    f_k0:       dsb 2
    f_off:      dsb 2
    f_seq:      dsb 2
    ; the orders (apuStreamOrder): a queue, its head written to the ports in
    ; the vblank until the receiver's acknowledge flips
    o_q:        dsb 4*OQN       ; three bytes an order (and a pad)
    o_head:     dsb 2
    o_count:    dsb 2           ; queued, the one on the ports included
    o_fly:      dsb 2           ; 1: the head order has been written to the ports
    o_par:      dsb 2           ; $00 / $40: orders acknowledged mod 2, as bit 6 of $2143
    o_code:     dsb 2           ; the code of the head order: $C0 / $C1
    o_sent:     dsb 2           ; times an order was written to the ports (tests)
    o_done:     dsb 2           ; orders acknowledged (tests)
    o_ack1:     dsb 2           ; of which seen by ord, at the next vblank (tests)
    o_miss:     dsb 2           ; 1: this frame is left empty for the order ord wrote
    as_oempty:  dsb 2           ; frames left empty for an order (tests)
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

.MACRO AS_ENTER                 ; php, phb, 16-bit, DBR = APUSTREAM_BANK
    php
    phb
    rep #$30
    .ACCU 16
    .INDEX 16
    pea AS_DBR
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
    pea AS_DBR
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
    sta.w rm_d                  ; (the deafness estimate is made from it below)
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
    ; ---- the three channels: indirect, tables in bank APUSTREAM_BANK
    ldx.w co_p
    lda #$41                    ; indirect, mode 1 (two registers)
    sta.l $004300,x
    lda #$40                    ; $2140-41
    sta.l $004301,x
    lda #APUSTREAM_BANK
    sta.l $004304,x
    ldx.w co_s
    lda #$40                    ; indirect, mode 0
    sta.l $004300,x
    lda #$42
    sta.l $004301,x
    lda #APUSTREAM_BANK
    sta.l $004304,x
    ldx.w co_n
    lda #$40
    sta.l $004300,x
    lda #$43
    sta.l $004301,x
    lda #APUSTREAM_BANK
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
    cmp #309
    beq +
    lda #262*16                 ; a frame in 1/16 lines
    bra ++
+   lda #312*16
++  sta.w as_l16
    ; ---- the re-arm hold's model: nothing seen yet; the deafness from the
    ; stock receiver's work (10 SPC700 cycles an iteration, 30 for the rest,
    ; 65 a line), 0 for a driver's own, learnt upwards from the pictures
    stz.w rm_p
    stz.w rm_go
    stz.w as_rmh
    stz.w as_rmf
    lda #$FFFF
    sta.w rm_of
    sta.w w_f
    sta.w p_c
    sta.w g_hs
    sta.w p_hs
    lda.w rm_d
    cmp #6000
    bcc +
    lda #255
    bra ++
+   asl a                       ; 10x + 30
    sta v_tmp
    asl a
    asl a
    clc
    adc v_tmp
    adc #30
    ldx #65
    stx v_s
    jsr div8
++  sta.w rm_d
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
    stz.w o_head
    stz.w o_count
    stz.w o_fly
    stz.w o_par
    stz.w o_sent
    stz.w o_done
    stz.w o_ack1
    stz.w o_miss
    stz.w as_oempty
    lda #$C0                    ; the receiver awaits $C0 first, its ack bit at 0
    sta.w o_code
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
    sta.w as_empty0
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
    jmp @out
+   lda.w o_count               ; an order: before anything that may give up on
    beq +                       ; the frame (a table not built, a bad acknowledge)
    jsr ord
    lda.w o_miss
    beq +
    jmp @oempty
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
    ; ---- the re-arm hold (NTSC), worked out before V is read: the slot that
    ; starts last at or before line w_from of the coming picture, and the lines
    ; its header must be held for the receiver, deaf from the predicted tick,
    ; to re-arm on it (Update plans it: w_*). Written after the V check.
    lda.w rm_go
    beq @nh0
    lda.l frame_count
    cmp.w w_f
    beq @pl                     ; the commit it was planned for
@nh0:
    lda #$FFFF
    sta v_n                     ; no hold
    jmp @nh1
@sw:
    jmp @slow                   ; (out of a branch's reach)
@pl:
    stx v_j                     ; 2k, for the patch
    lda.w f_ok                  ; Update worked it out for the c and the rows it
    beq @sw                   ; expected (the receiver at line 225 of the
    cpy.w buf                   ; picture shown), for B
    bne @sw
    lda.w f_c
    cmp #$FFFF
    bne +
    lda.w f_ok                  ; any c: its own header (2), or none (3)
    cmp #3
    beq @fn
    bra @fh
+   cmp v_s
    bne @sw
    lda v_cpl
    beq +
    lda #0
    bra ++
+   lda v_row
++  cmp.w f_rlo
    bcc @sw
    cmp.w f_rhi
    beq +
    bcs @sw
+   ldx.w f_ok
    cpx #1
    bne +
    clc                         ; 1: slot f_seq, f_k0 + r lines
    adc.w f_k0
    sta v_bank
    lda.w f_off
    sta v_n
    lda.w f_seq
    sta v_lines
    bra @fx
+   cpx #2
    beq @fh
@fn:
    lda #$FFFF                  ; 3: no hold
    sta v_n
    bra @fx
@fh:                            ; 2: c's own header, f_k0 lines, if longer than
    lda.w bend,y                ; the head hold (PAL), never the terminator (an
    sec                         ; empty table)
    sbc.w b0,y
    cmp v_tmp
    beq +
    lda.w f_k0
    cmp.w h_hold
    bcc +
    beq +
    sta v_bank
    lda v_o
    sta v_n
    lda v_s
    sta v_lines
    bra @fx
+   lda #$FFFF
    sta v_n
@fx:
    jmp @nh
@slow:
    lda #$FFFF
    sta v_n
    lda v_tmp                   ; as_ln offset of c's slot
    asl a
    clc
    adc.w bkbase,y
    tax
    stx v_wb
    lda.w bend,y                ; ...and of the terminator
    sec
    sbc.w b0,y
    asl a
    clc
    adc.w bkbase,y
    sta v_lim
    cpx v_lim
    bcc +
    jmp @nh                     ; an empty table: nothing to hold
+   lda v_cpl                   ; base: c's first row this picture, in region lines
    beq +
    lda #0
    bra ++
+   lda v_row
++  clc
    adc.w as_ln,x
    sta v_seq
    lda.w w_from
    bmi @nhd                    ; before line 0: c's own header
    lda.w w_from
    clc
    adc v_seq
    sta v_t2
    lda v_lim                   ; the last slot from c on that starts at or
    sta.w w_hi                  ; before v_t2, never the terminator: a binary
@bs:                            ; search (as_ln grows), 6 steps at most for 62
    txa                         ; slots; X = lo (as_ln,x <= v_t2), w_hi = hi
    clc                         ; (excluded)
    adc #2
    cmp.w w_hi
    bcs @bd                     ; hi - lo = 2: lo
    txa
    clc
    adc.w w_hi
    lsr a
    and #$FFFE                  ; mid, an even offset, lo < mid < hi
    phx
    tax
    lda.w as_ln,x
    cmp v_t2
    beq +
    bcc +
    stx.w w_hi                  ; starts after v_t2: hi = mid
    plx
    bra @bs
+   pla                         ; lo = mid
    bra @bs
@bd:
    cpx v_wb
    beq @nhd
    lda.w as_ln,x               ; the slot's first line in the picture
    sec
    sbc v_seq
    bra @nhc
@nhd:
    lda #0
@nhc:
    sta v_bank
    lda.w w_wake                ; lines held: up to w_wake
    sec
    sbc v_bank
    bmi @nh
    cmp #HL+1
    bcc @nh                     ; no longer than a header anyway
    cmp.w w_lim
    bcs @nh                     ; costs more than it saves, or over HMAX
    sta v_bank
    cpx v_wb
    bne +
    cmp.w h_hold                ; c's own header: never shorter than the head hold
    bcc @nh                     ; (PAL), which the reach counts
    beq @nh
+
    txa                         ; slot index * 2
    sec
    sbc.w bkbase,y
    sta v_t2
    lsr a
    clc
    adc.w b0,y
    sta v_lines                 ; its seq
    lda v_t2                    ; table offset: index * 6
    asl a
    adc v_t2                    ; C = 0
    adc.w bbase,y
    sta v_n
@nh:
    ldx v_j
@nh1:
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
++  lda v_n                     ; the re-arm hold
    cmp #$FFFF
    beq +
    tay
    lda v_bank
    sta.w g_hc
    sep #$20
    .ACCU 8
    sta.w as_t1,y
    sta.w as_t2,y
    sta.w as_t3,y
    rep #$20
    .ACCU 16
    lda v_lines
+   sta.w g_hs
    lda v_o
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
    lda.l frame_count           ; the commit's frame and tick count, for the model
    sta.w g_fc
    lda.l $002141
    and #$00FF
    sta.w g_tk
    stz.w g_ready               ; = committed: the active part builds the next B and F
    bra @ret
@bad:
    inc.w as_bad
    bra @ret
@abort:
    inc.w as_abort
@ret:
    rep #$30
    .ACCU 16
    .INDEX 16
    lda.w o_count               ; a second order, if the first was taken already
    beq @out
    jsr ordmore
    bra @out
@oempty:                        ; the receiver missed the order (deaf over the
    lda #(as_empty0 & $FFFF)    ; vblank): this frame's HDMA writes nothing, the
    ldx.w co_p                  ; order stays on the ports until it hears it.
    sta.l $004302,x             ; No commit: the next vblank commits as after a
    ldx.w co_s                  ; late frame (V was checked by ordsend, a few
    sta.l $004302,x             ; cycles ago)
    ldx.w co_n
    sta.l $004302,x
    inc.w as_oempty
@out:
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
+   jsr rearm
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
+   jsr rmfast
    lda #1
    sta.w g_ready
@ret:
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; rearm (from apuStreamUpdate, NTSC): the re-arm hold.
;
; In NTSC the receiver's 50 Hz tick moves about 52 lines a picture and falls
; inside it four pictures in six; deaf, the receiver lets rows go by, then
; drops every row up to the next header of its entry, and that header only
; comes next frame: the rest of the picture is lost (measured: 43 % of the
; frames with 2 860 SPC700 cycles of work a tick, 56 % with 7 000; run.py
; bound). So a commit holds the header of the slot that starts last before
; the predicted tick until the predicted end of the deafness: no row is sent
; while the receiver is deaf, and it re-arms on that header (its own entry's,
; or the next one's with its entry complete) once awake.
;
; The tick model: a line where the receiver stopped short in a picture is a
; tick seen; two seen ticks give the period (frames * lines + lines between,
; over the ticks counted between them), and each one seen after resets the
; phase and moves the period by its error over the ticks between (at most
; half a line). A picture whose stop says the hold came and went while the
; receiver was still deaf makes the deafness estimate grow (by RDUP lines).
; Nothing here is needed for the stream to be right: a wrong model only costs
; lines.
;------------------------------------------------------------------------------
rearm:
    .ACCU 16
    .INDEX 16
.IF RPAL == 0
    lda.w vlim
    cmp #309
    bne +
    rts
+
.ENDIF
.IF RNTSC == 0
    lda.w vlim
    cmp #259
    bne +
    rts
+
.ENDIF
    ; ---- the picture of the commit before (frame p_fc), read only if this
    ; commit came the frame after it: then the acknowledge is that picture's
    lda.w p_c
    cmp #$FFFF
    bne +
    jmp @pred
+   lda.w p_fc
    inc a
    cmp.w g_fc
    beq +
    jmp @pred
+   ldy.w p_cb
    lda.w p_c
    sec
    sbc.w b0,y
    asl a
    clc
    adc.w bkbase,y
    tax
    lda.w as_ln,x
    clc
    adc.w p_r
    sta v_n                     ; its first row, in region lines
    lda.w bend,y
    sec
    sbc.w b0,y
    asl a
    clc
    adc.w bkbase,y
    tax
    lda.w as_ln,x
    sec
    sbc v_n
    sta v_wb                    ; the table's lines in the picture
    lda.w p_hs
    cmp #$FFFF
    beq +
    lda v_wb
    clc
    adc.w p_hc
    sec
    sbc #HL
    sta v_wb
+   lda v_wb
    cmp #225
    bcc +
    lda #225
+   sta v_wb                    ; ...the lines HDMA ran
    lda.w a_s                   ; where the receiver stopped: seq v_j, rows v_row,
    sta v_j                     ; or (v_cpl) at the header of v_j
    lda.w g_r
    sta v_row
    stz v_cpl
    lda.w a_cpl
    beq +
    inc v_j
    inc v_cpl
+   lda v_j
    cmp.w p_c
    bcs +
    jmp @pred
+   cmp.w bend,y
    beq +
    bcc +
    jmp @pred
+   stz v_t2                    ; v_t2: v_j's first line in the picture
    lda v_j
    cmp.w p_c
    beq @st
    sec
    sbc.w b0,y
    asl a
    clc
    adc.w bkbase,y
    tax
    lda.w as_ln,x
    sec
    sbc v_n
    sta v_t2
    lda.w p_hs                  ; a hold before it
    cmp v_j
    bcs @st
    lda v_t2
    clc
    adc.w p_hc
    sec
    sbc #HL
    sta v_t2
@st:
    lda #HL                     ; v_bank: lines of its header
    sta v_bank
    lda v_j
    cmp.w p_hs
    bne +
    lda.w p_hc
    sta v_bank
+   stz v_tmp                   ; v_tmp: its first row in the picture
    lda v_j
    cmp.w p_c
    bne +
    lda.w p_r
    sta v_tmp
+   lda v_cpl
    bne @hdr
    lda v_t2                    ; S = first line + header + rows got here
    clc
    adc v_bank
    clc
    adc v_row
    sec
    sbc v_tmp
    sta v_t2
    lda v_j
    cmp.w p_hs
    bne @cls
    lda v_row
    cmp v_tmp
    bne @cls
    bra @amb                    ; stopped right after the hold
@hdr:
    lda v_j
    cmp.w p_hs
    beq @amb                    ; stopped right before the hold
@cls:
    lda v_t2
    inc a
    inc a
    cmp v_wb
    bcc +
    jmp @pred                   ; up to the end: no tick, or the hold worked
+   lda v_t2
    cmp #HL+2
    bcs @exact
    jmp @pred                   ; at the top: the tick fell before line 0
@amb:                           ; the receiver woke after the hold: longer
    inc.w as_rmf
    lda.w rm_d
    clc
    adc #RDUP
    cmp #255
    bcc +
    lda #255
+   sta.w rm_d
    jmp @pred
@exact:                         ; a tick at line v_t2 of picture p_fc
    asl a
    asl a
    asl a
    asl a
    sta v_t2
    lda.w p_tk                  ; v_s: ticks since the last one seen
    sec
    sbc.w rm_otk
    and #$00FF
    sta v_s
    lda.w rm_p
    beq @init
    lda.w p_tp
    cmp #$8000
    beq @init
    lda v_t2
    sec
    sbc.w p_tp
    sta v_tmp                   ; e = seen - predicted
    bpl +
    eor #$FFFF
    inc a
+   cmp #512
    bcs @init                   ; 32 lines off or more: the period again
    ldx v_s
    beq @ref
    jsr div8                    ; |e| / ticks
    cmp #9
    bcc +
    lda #8
+   bit v_tmp
    bpl +
    eor #$FFFF
    inc a
+   clc
    adc.w rm_p
    sta.w rm_p
    bra @ref
@init:                          ; (frames * lines + dT) / ticks since the last one seen
    stz.w rm_p
    lda.w rm_of
    cmp #$FFFF
    beq @ref
    lda v_s
    beq @ref
    lda.w p_fc
    sec
    sbc.w rm_of
    beq @ref
    cmp #13                     ; 12 frames at most: the sum stays below 65536
    bcs @ref
    tax
    lda v_t2
    sec
    sbc.w rm_ot
-   clc
    adc.w as_l16
    dex
    bne -
    jsr div8
    cmp.w as_l16
    bcc @ref                    ; under a frame: not followed (several ticks a picture)
    sta.w rm_p
@ref:
    lda.w p_fc
    sta.w rm_of
    sta.w rm_f
    lda v_t2
    sta.w rm_ot
    sta.w rm_t
    lda.w p_tk
    sta.w rm_otk
@pred:
    ; ---- this commit, for the next call
    lda #$8000
    ldx.w w_f
    cpx.w g_fc
    bne +
    lda.w w_t
+   sta.w p_tp
    lda.w g_c
    sta.w p_c
    lda.w g_r
    sta.w p_r
    lda.w g_cb
    sta.w p_cb
    lda.w g_fc
    sta.w p_fc
    lda.w g_tk
    sta.w p_tk
    lda.w g_hc
    sta.w p_hc
    lda.w g_hs
    sta.w p_hs
    cmp #$FFFF
    beq +
    inc.w as_rmh
+   ; ---- the next commit's hold (frame g_fc + 1)
    stz.w rm_go
    lda #$FFFF
    sta.w w_f
    lda.w rm_p
    bne +
    rts
+   lda.w rm_d
    clc
    adc #RLATE+2
    asl a
    asl a
    asl a
    asl a
    sta v_s                     ; a tick before -v_s/16 deafens no line of the picture
    lda.w g_fc
    inc a
    sta v_j
    sec
    sbc.w rm_f
    cmp #65
    bcc @nrm
    stz.w rm_p                  ; the model too old: start again
    lda #$FFFF
    sta.w rm_of
    rts
@nrm:
    lda.w rm_t
    clc
    adc v_s
    bpl +
    lda.w rm_t
    clc
    adc.w rm_p
    sta.w rm_t
    bra @nrm
+   lda.w rm_f
    cmp v_j
    beq +
    lda.w rm_t
    sec
    sbc.w as_l16
    sta.w rm_t
    inc.w rm_f
    bra @nrm
+   lda v_j
    sta.w w_f
    lda.w rm_t
    sta.w w_t
    bmi +
    cmp #225*16
    bcc +
    rts                         ; no tick in that picture
+   ldx #4                      ; the line: rm_t / 16, signed
-   cmp #$8000
    ror a
    dex
    bne -
    sta v_t2
    sec
    sbc #RE
    sta.w w_from
    lda v_t2
    clc
    adc #RLATE+1
    adc.w rm_d
    sta.w w_wake
    lda v_t2                    ; w_lim: the lines it would save, at most HMAX + 1
    bpl +
    lda #0
+   eor #$FFFF
    sec
    adc #225+HL
    cmp #HMAX+2
    bcc +
    lda #HMAX+1
+   sta.w w_lim
    lda #1
    sta.w rm_go
    rts

; rmfast: the re-arm hold worked out now for the commit the vblank part will
; most likely make: B at the receiver's place at line 225 of the picture shown
; now (B starts at g_c: in B's lines that is g_r + 225 less the hold shown).
; The vblank part then only checks c and the row against a range. f_ok:
; 1 hold slot f_seq (table offset f_off) f_k0 + r lines, 2 hold c's own header
; f_k0 lines, 3 no hold; valid for c = f_c ($FFFF: any) and r in f_rlo..f_rhi.
rmfast:
    .ACCU 16
    .INDEX 16
    stz.w f_ok
    lda.w rm_go
    bne +
    rts
+   lda.w w_from
    bpl +
    lda #$FFFF                  ; before line 0: c's own header, w_wake lines
    sta.w f_c                   ; whatever c and r
    lda.w w_wake
    sta.w f_k0
    cmp #HL+1
    bcc @hn
    cmp.w w_lim                 ; (a count byte past 127 would read as repeat)
    bcs @hn
    lda #2
    sta.w f_ok
    rts
@hn:
    lda #3
    sta.w f_ok
    rts
+   lda.w g_r
    clc
    adc #225
    ldx.w g_hs
    cpx #$FFFF
    beq +
    clc
    adc #HL
    sec
    sbc.w g_hc
+   sta v_t2                    ; the expected place, in B's lines
    ldy.w buf
    lda.w bend,y
    sec
    sbc.w b0,y
    asl a
    clc
    adc.w bkbase,y
    sta v_lim                   ; the terminator's offset
    ldx.w bkbase,y
    jsr @walk                   ; c': the slot holding that place
    stx v_wb
    txa
    sec
    sbc.w bkbase,y
    lsr a
    clc
    adc.w b0,y
    sta.w f_c
    lda v_t2
    sec
    sbc.w as_ln,x
    sec
    sbc #HL
    bpl +
    lda #0                      ; in the header: c' acknowledged at row 0
+   clc
    adc.w as_ln,x
    clc
    adc.w w_from
    sta v_t2                    ; the target line
    jsr @walk                   ; k
    stx v_j
    ; the rows r of c' that keep k: ln[c'] + r + w_from < ln[k+1]
    lda.w as_ln+2,x
    clc                         ; - w_from - 1
    sbc.w w_from
    ldx v_wb
    sec
    sbc.w as_ln,x
    bpl +
    rts
+   sta.w f_rhi
    stz.w f_rlo
    lda v_j
    cmp v_wb
    bne @nk
    ; k = c': its own header for w_wake lines, if that is a hold (r < rhi only)
    lda.w w_wake
    sta.w f_k0
    lda.w w_wake
    cmp #HL+1
    bcc @none
    cmp.w w_lim
    bcs @none
    lda #2
    sta.w f_ok
    rts
@nk:
    ; and ln[k] <= ln[c'] + r + w_from
    ldx v_j
    lda.w as_ln,x
    sec
    sbc.w w_from
    ldx v_wb
    sec
    sbc.w as_ln,x
    bmi +
    sta.w f_rlo
+   ldx v_j                     ; k0 = w_wake - ln[k] + ln[c']
    lda.w w_wake
    sec
    sbc.w as_ln,x
    ldx v_wb
    clc
    adc.w as_ln,x
    sta.w f_k0
    clc                         ; the hold at r = rlo: no longer than a header,
    adc.w f_rlo                 ; or over the limit: none for the whole range
    bmi @none                   ; (it only grows with r: a range cut short
    cmp #HL+1                   ; of the limit is still a fast "none")
    bcc @lim
    cmp.w w_lim
    bcs @none
    lda.w w_lim                 ; r up to w_lim - 1 - k0
    dec a
    sec
    sbc.w f_k0
    cmp.w f_rhi
    bcs +
    sta.w f_rhi
+   ldx v_j
    txa
    sec
    sbc.w bkbase,y
    sta v_tmp
    lsr a
    clc
    adc.w b0,y
    sta.w f_seq
    lda v_tmp
    asl a
    adc v_tmp
    adc.w bbase,y
    sta.w f_off
    lda #1
    sta.w f_ok
    rts
@lim:                           ; too short at rlo: not worked out here
    rts
@none:
    lda #3
    sta.w f_ok
    rts
@walk:                          ; X: from this offset, the last slot whose first
    inx                         ; line is <= v_t2, never the terminator
    inx
    cpx v_lim
    bcs +
    lda.w as_ln,x
    cmp v_t2
    bcc @walk
    beq @walk
+   dex
    dex
    rts

;------------------------------------------------------------------------------
; The vblank part's order steps (16-bit, DBR = APUSTREAM_BANK; they leave IRQs masked,
; the caller's plp gives I back). The head order, once written, stays the
; head until bit 6 of the receiver's $F7 moves off o_par: taken, dropped.
; ord, first thing in the vblank part: the head order taken, the next one is
; written; not taken, the same one again (HDMA has overwritten the ports
; since), same code, same bytes, which the receiver ignores if it took it in
; the meantime. ordmore, last thing: if the receiver took the order written
; by ord while the vblank part ran (it needs about 2 lines, the commit takes
; 3 to 8), the next one goes out too: two a vblank, so that a vblank the
; receiver missed (deaf in its tick) leaves no lasting backlog. An order is
; written only while V is in the vblank (HDMA writes nothing), never in the
; picture, where a byte of ours could join a row.
;------------------------------------------------------------------------------
ord:
    stz.w o_miss
    lda.w o_fly
    beq ordsend
    jsr oack
    bne +
    inc.w o_miss                ; not taken: missed, write it again
    bra ordsend
+   inc.w o_ack1
    lda.w o_count
    bne ordsend
    rts

ordmore:
    lda.w o_fly
    beq +
    jsr oack
    beq +                       ; not taken yet: it is still on the ports
    lda.w o_count
    bne ordsend
+   rts

; oack: Z = 0 when the receiver has taken the head order (then dropped)
oack:
    sep #$20
    .ACCU 8
-   lda.l $002143               ; read twice: the receiver may be writing it
    cmp.l $002143
    bne -
    eor.w o_par
    and #$40
    rep #$20                    ; (Z kept)
    .ACCU 16
    beq +
    lda.w o_par
    eor #$40
    sta.w o_par
    lda.w o_code
    eor #1
    sta.w o_code
    stz.w o_fly
    inc.w o_done
    lda.w o_head
    inc a
    and #OQN-1
    sta.w o_head
    dec.w o_count
    lda #1                      ; Z = 0
+   rts

; ordsend: the head order to the ports, if V is still in the vblank (else
; o_miss = 0: the caller keeps the frame as it is)
ordsend:
    sei
    AS_READ_V
    cmp #225
    bcc ++
    cmp.w vlim
    bcs ++
    lda.w o_head
    asl a
    asl a
    tax
    sep #$20
    .ACCU 8
    lda #$FF                    ; no code first: the receiver must not pair
    sta.l $002143               ; the code it awaits with half-written bytes
    rep #$20
    .ACCU 16
    lda.w o_q,x
    sta.l $002140               ; $2140, $2141
    sep #$20
    .ACCU 8
    lda.w o_q+2,x
    sta.l $002142
    lda.w o_code
    sta.l $002143               ; the code last
    rep #$20
    .ACCU 16
    lda #1
    sta.w o_fly
    inc.w o_sent
    rts
++  stz.w o_miss
    rts

; div8: A = A / v_s (hardware divider, 16 / 8 bits), interrupts held off
div8:
    .ACCU 16
    .INDEX 16
    php
    sei
    sta.l $004204
    sep #$20
    .ACCU 8
    lda v_s
    sta.l $004206
    rep #$20
    .ACCU 16
    nop                         ; 16 cycles for the quotient
    nop
    nop
    nop
    nop
    nop
    nop
    nop
    lda.l $004214
    plp
    rts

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
    stz v_ln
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

; term: the terminator at v_ty (and its line: the table's length)
term:
    .ACCU 16
    .INDEX 16
    ldy v_bk
    lda v_ln
    sta.w as_ln,y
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
    lda v_ln                    ; the slot's first line; the next one's after it
    sta.w as_ln,y
    sec                         ; + HL + m
    adc.w as_qrows,x
    adc #HL-1
    sta v_ln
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
+   lda.w p_c
    cmp #$FFFF
    beq +
    jsr @sub
    sta.w p_c
+   lda.w p_hs
    cmp #$FFFF
    beq +
    jsr @sub
    sta.w p_hs
+   lda.w g_hs
    cmp #$FFFF
    beq +
    jsr @sub
    sta.w g_hs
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
    pea AS_DBR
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
    pea AS_DBR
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
    pea AS_DBR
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
; u16 apuStreamOrder(u8 b0, u8 b1, u8 b2): queue an order for the driver
;------------------------------------------------------------------------------
; Stack after php + phb: b2 at 6,s, b1 at 8,s, b0 at 10,s. The vblank part,
; from an nmiSet() callback, may take an order off the head between two of
; these instructions (sei does not hold the NMI back; it keeps an IRQ handler
; out): the slot written is head + count before as after it, never one the
; vblank part reads, and the count goes up last, in one instruction.
; Returns 1, or 0: the queue is full or the stream is not running.
;------------------------------------------------------------------------------
apuStreamOrder:
    php
    phb
    sei
    rep #$30
    .ACCU 16
    .INDEX 16
    pea AS_DBR
    plb
    plb
    lda.w as_on
    beq @no
    lda.w o_count
    cmp #OQN
    bcs @no
    clc
    adc.w o_head
    and #OQN-1
    asl a
    asl a
    tax
    sep #$20
    .ACCU 8
    lda 10,s                    ; b0
    sta.w o_q,x
    lda 8,s                     ; b1
    sta.w o_q+1,x
    lda 6,s                     ; b2
    sta.w o_q+2,x
    rep #$20
    .ACCU 16
    inc.w o_count               ; last: the vblank part sees the order whole
    lda #1
    bra @ret
@no:
    lda #0
@ret:
    plb
    plp
    rtl

; u16 apuStreamOrders(void): orders queued and not yet taken by the receiver
apuStreamOrders:
    AS_ENTER
    lda.w o_count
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
    stz.w o_count               ; orders not sent are dropped
    stz.w o_fly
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
