;==============================================================================
; OpenSNES - a queue of VRAM uploads, drained by one routine
;==============================================================================
; A game that streams graphics during play (sprite frames, map rows and
; columns) makes several small VRAM transfers in each VBlank. Called from C
; one by one, each costs about as much to set up as it does to run (issue
; #165). Here the transfers are noted during the
; frame — five words each, vramQueuePush() below — and sent in VBlank by
; vramQueueFlush().
;
; void vramQueueFlush(void)
;
; Call it in VBlank (right after WaitForVBlank()) or in force blank: it
; writes VRAM. No argument; A is 16-bit on return.
;
; The entries are five arrays of words in plain RAM, indexed by entry * 2
; (structure of arrays: one index register serves them all).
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

.EQU VRAM_QUEUE_ENTRY_COST 80   ; vramqueue.h says the same

; The arrays, vram_queue_count, vram_queue_cost and the capacity word
; vram_queue_max are the project's (templates/vramqueue_ram.asm, at the
; size VRAM_QUEUE_MAX of its Makefile, 32 by default): the library is
; built once for every project and reads the capacity at run time.

.SECTION ".text.vramQueueFlush" SUPERFREE

vramQueueFlush:
    php
    phb
    pea.w $0000
    plb
    plb                     ; bank $00: the registers and the queue, both by `.w`
    rep #$30
    .ACCU 16
    .INDEX 16
    stz.w vram_queue_published  ; FIRST: from here on a lag frame sends nothing
    lda.w vram_queue_count
    beq @out
    cmp.l vram_queue_max
    beq +
    bcc +
    lda.l vram_queue_max    ; a count nobody could have pushed: do not run past the arrays
+   asl a
    sta.b tcc__r9           ; end of the queue, in bytes
    lda.w vram_queue_sent   ; read after the store above: no lag frame moves it now
    asl a
    cmp.b tcc__r9
    bcc +                   ; start after what lag frames sent
    beq @sent               ; lag frames sent them all
    lda.w #0                ; sent > count: the count was emptied by hand, all new
+   tax
    sep #$20
    .ACCU 8
    lda #$01
    sta.w $4300             ; channel 0: two registers, a word at a time
    lda #$18
    sta.w $4301             ; to VMDATAL
    ; A 8-bit, X/Y 16-bit for the whole loop: the three word registers go
    ; through Y, so no entry pays a rep/sep (619 master cycles an entry
    ; beyond its bytes, 670 with the switches; 2026-10-26)
@entry:
    ldy.w vram_queue_size,x
    beq @next               ; a transfer of 0 bytes is 65,536 to the DMA: skip it
    sty.w $4305
    ldy.w vram_queue_addr,x
    sty.w $2116
    ldy.w vram_queue_src,x
    sty.w $4302
    lda.w vram_queue_step,x
    sta.w $2115
    lda.w vram_queue_bank,x
    sta.w $4304
    lda #$01
    sta.w $420B             ; go (this byte only: HDMAEN is not touched)
@next:
    inx
    inx
    cpx.b tcc__r9
    bcc @entry
    lda #$80
    sta.w $2115             ; VMAIN as the rest of the library leaves it
    rep #$20
    .ACCU 16
@sent:
    stz.w vram_queue_count
@out:
    stz.w vram_queue_cost   ; also when the count was emptied by hand
    stz.w vram_queue_sent
    plb
    plp
    rtl

.ENDS

;------------------------------------------------------------------------------
; u16 vramQueueFlushUntil(u16 line)
;   6,s line (after php, phb)
; Returns the entries left in the queue.
;
; Sends, in order, the entries that end before scanline `line` begins, and
; moves the others to the head of the queue, in order, for the next flush.
; The vertical counter is read once: the lines left, at 1324 master cycles
; each (DRAM refresh taken out), make a budget in the units of
; vram_queue_cost (bytes; one byte is 8 master cycles of DMA), from which
; VRAM_QUEUE_UNTIL_COST pays for this routine up to its first DMA. The cut
; is found by halving over vram_queue_cum, so its cost does not grow with
; the queue. Outside the vertical blank (HVBJOY bit 7 clear) nothing is sent.
; Reading the counter clears the H/V latch flag (STAT78) and latches anew
; (SLHV, with WRIO bit 7 set, as crt0 leaves it): snesdev-wiki "PPU
; registers", OPVCT and STAT78 (corpus chunk 7a230e740aeb9460).
;
; Lag frames: the entries vramQueueFlushLag() already sent (the first
; vram_queue_sent) are not sent again; they are dropped with the others
; sent, and their cost goes with them. The publication is cancelled by the
; routine's first store, before it reads anything: a lag-frame NMI that
; lands anywhere after it finds vram_queue_published at 0 and sends nothing,
; so the entries can move (MVN) under it. vram_queue_sent is read after
; that store, so it counts every entry a lag frame sent, and is set back
; to 0 at the end.
;
; u16 vramQueueReclaim(void)
; Returns the entries left in the queue.
;
; The same routine with nothing to send (it enters with `line` 0): cancels
; the publication, drops the entries lag frames sent, moves the others to
; the head and fixes vram_queue_count, vram_queue_cost and vram_queue_cum.
; It reads neither HVBJOY nor the counter and writes no PPU register: the
; main thread may call it at any time, as vramQueueFlushUntil(0).
;------------------------------------------------------------------------------
.EQU VRAM_QUEUE_UNTIL_COST 184  ; bytes from the counter read to the first entry: 1430 master cycles measured (luna, SlowROM), 1472 here

;------------------------------------------------------------------------------
; The halving search of vramQueueFlushUntil and vramQueueFlushLag passes at
; most bits(hi - lo) times; its cost, and that of this count, come off the
; budget before it runs (the budget counted from the counter read to the
; first entry's loop otherwise, VRAM_QUEUE_UNTIL_COST). In: tcc__r10 = lo,
; tcc__r5 = hi, tcc__r9+2 = budget; 16-bit A/X/Y. Clobbers A, Y, tcc__r0.
; A budget that goes below 0 is 0: nothing beyond lo then fits.
; Measured on luna (SlowROM, 32 entries of 128 bytes, five passes): 2694
; master cycles from the counter read to the first entry beyond the 1454 of
; the path without a search; charged 5 * 64 + 24 bytes = 2752 cycles.
; Without this charge the search ran on the blank's time: the stress fixture
; testing/fixtures/stress/vram_lag wrote up to 300 bytes into active display.
;------------------------------------------------------------------------------
.EQU VRAM_QUEUE_HALF_COST 64    ; bytes a pass (512 master cycles), the count included
.EQU VRAM_QUEUE_SEARCH_COST 24  ; bytes, once: the count and its charge
.MACRO VRAM_QUEUE_CHARGE_SEARCH
    ldy.w #0                ; before the subtraction: ldy sets Z
    lda.b tcc__r5
    sec
    sbc.b tcc__r10          ; hi - lo
-   beq +
    iny
    lsr a
    bra -
+   tya
    asl a
    asl a
    asl a
    asl a
    asl a
    asl a                   ; VRAM_QUEUE_HALF_COST (64) a pass
    clc
    adc.w #VRAM_QUEUE_SEARCH_COST
    sta.b tcc__r0
    lda.b tcc__r9+2
    sec
    sbc.b tcc__r0
    bcs +
    lda.w #0
+   sta.b tcc__r9+2
.ENDM

.SECTION ".text.vramQueueFlushUntil" SUPERFREE

vramQueueReclaim:
    php
    phb
    pea.w $0000
    plb
    plb                     ; bank $00: the registers and the queue, both by `.w`
    rep #$30
    .ACCU 16
    .INDEX 16
    stz.w vram_queue_published  ; FIRST: from here on a lag frame sends nothing
    lda.w #0                ; line 0: send nothing
    bra vramQueueUntilBody

vramQueueFlushUntil:
    php
    phb
    pea.w $0000
    plb
    plb                     ; bank $00: the registers and the queue, both by `.w`
    rep #$30
    .ACCU 16
    .INDEX 16
    stz.w vram_queue_published  ; FIRST: from here on a lag frame sends nothing
    lda 6,s                 ; line

vramQueueUntilBody:         ; A = line (0: send nothing), 16-bit A/X/Y
    .ACCU 16
    .INDEX 16
    sta.b tcc__r0           ; line
    lda.w vram_queue_count
    bne +
    jmp @done               ; nothing queued: 0 left
+   cmp.l vram_queue_max
    beq +
    bcc +
    lda.l vram_queue_max    ; a count nobody could have pushed: do not run past the arrays
+   sta.b tcc__r10+2        ; entries queued
    lda.w vram_queue_sent   ; read after the store above: no lag frame moves it now
    cmp.b tcc__r10+2
    beq +
    bcc +                   ; the first entry not yet sent
    lda.w #0                ; sent > count: the count was emptied by hand, all new
+   sta.b tcc__r10          ; s: lo of the search, and k if nothing fits
    sta.b tcc__r0h          ; s, kept
    lda.b tcc__r0
    bne +
@to_none:
    brl @none               ; line 0 (vramQueueReclaim): send nothing; and the branches below
+   sep #$20
    .ACCU 8
    lda.w $4212
    bpl @to_none            ; HVBJOY: not in the vertical blank, send nothing
    lda.w $213F             ; STAT78: latch flag clear, OPVCT reads its low byte next
    lda.w $2137             ; SLHV: latch the counters
    lda.w $213D             ; OPVCT low
    xba
    lda.w $213D             ; OPVCT high: bit 8, the rest open bus
    and #$01
    xba
    rep #$20
    .ACCU 16
    inc a                   ; the line under way is not counted
    sta.b tcc__r9+2
    lda.b tcc__r0           ; line
    sec
    sbc.b tcc__r9+2
    bcc @to_none            ; `line` already begun
    beq @to_none
    sta.b tcc__r9+2         ; n lines; 1324 / 8 = 165 bytes each: 165 n = 33 (5 n)
    asl a
    asl a
    clc
    adc.b tcc__r9+2         ; 5 n
    sta.b tcc__r9+2
    asl a
    asl a
    asl a
    asl a
    asl a
    clc
    adc.b tcc__r9+2         ; 165 n (n <= 312: no carry)
    sec
    sbc.w #VRAM_QUEUE_UNTIL_COST
    bcc @to_none
    sta.b tcc__r9+2         ; the budget, in bytes
    ; what lag frames sent is paid already: the budget counts from cum[s - 1]
    lda.b tcc__r10
    beq @based
    asl a
    tax
    lda.w vram_queue_cum-2,x
    clc
    adc.b tcc__r9+2
    bcc +
    lda.w #$FFFF            ; saturated, like the costs
+   sta.b tcc__r9+2
@based:
    ; the cut: the largest k with cum[k - 1] <= budget
    lda.b tcc__r10+2
    asl a
    tax
    lda.w vram_queue_cum-2,x
    cmp.b tcc__r9+2
    bcc @all
    beq @all                ; everything fits: the usual case
    lda.b tcc__r10+2        ; lo = s fits; hi = count - 1 is the most that may
    dec a
    sta.b tcc__r5
    VRAM_QUEUE_CHARGE_SEARCH
@half:
    lda.b tcc__r10
    cmp.b tcc__r5
    bcs @cut                ; lo = hi
    clc
    adc.b tcc__r5
    inc a
    lsr a                   ; mid = (lo + hi + 1) / 2, at least 1
    tay
    asl a
    tax
    lda.w vram_queue_cum-2,x
    cmp.b tcc__r9+2
    beq +
    bcs @over
+   sty.b tcc__r10          ; cum[mid - 1] fits: lo = mid
    bra @half
@over:
    dey
    sty.b tcc__r5          ; it does not: hi = mid - 1
    bra @half
@none:
    rep #$20
    .ACCU 16
    lda.b tcc__r0h
    sta.b tcc__r10          ; k = s
    bra @cut
@all:
    lda.b tcc__r10+2
    sta.b tcc__r10          ; k = count
@cut:
    lda.b tcc__r10
    cmp.b tcc__r0h
    beq @keep               ; nothing fits beyond what lag frames sent
    asl a
    sta.b tcc__r9           ; end of what is sent, in bytes
    lda.b tcc__r0h
    asl a
    tax                     ; from the first entry not yet sent
    sep #$20
    .ACCU 8
    lda #$01
    sta.w $4300             ; channel 0: two registers, a word at a time
    lda #$18
    sta.w $4301             ; to VMDATAL
@entry:                     ; vramQueueFlush's loop
    ldy.w vram_queue_size,x
    beq @next
    sty.w $4305
    ldy.w vram_queue_addr,x
    sty.w $2116
    ldy.w vram_queue_src,x
    sty.w $4302
    lda.w vram_queue_step,x
    sta.w $2115
    lda.w vram_queue_bank,x
    sta.w $4304
    lda #$01
    sta.w $420B
@next:
    inx
    inx
    cpx.b tcc__r9
    bcc @entry
    lda #$80
    sta.w $2115             ; VMAIN as the rest of the library leaves it
    rep #$20
    .ACCU 16
@keep:
    ; What did not fit moves to the head, in order. This is RAM work and
    ; needs no blank, but it runs before the return: about 1000 mclk an
    ; entry left, which the caller's blank pays too (vramqueue.h says so).
    lda.b tcc__r10+2
    sec
    sbc.b tcc__r10
    sta.w vram_queue_count  ; entries left
    bne +
    stz.w vram_queue_cost   ; all sent
    brl @done
+   ldx.b tcc__r10
    bne +
    brl @done               ; nothing sent: the queue is as it was
+
    asl a
    dec a
    sta.b tcc__r5          ; bytes to move - 1, as MVN counts
    lda.b tcc__r10
    asl a
    sta.b tcc__r9           ; 2 k
    tax
    lda.w vram_queue_cum-2,x
    sta.b tcc__r9+2         ; the cost of what was sent
    phb
.MACRO VRAM_QUEUE_MOVE ARGS ARR
    lda.w #ARR
    clc
    adc.b tcc__r9
    tax                     ; from entry k
    ldy.w #ARR              ; to entry 0
    lda.b tcc__r5
    mvn $00,$00
.ENDM
    VRAM_QUEUE_MOVE vram_queue_src
    VRAM_QUEUE_MOVE vram_queue_bank
    VRAM_QUEUE_MOVE vram_queue_addr
    VRAM_QUEUE_MOVE vram_queue_size
    VRAM_QUEUE_MOVE vram_queue_step
    VRAM_QUEUE_MOVE vram_queue_cum
    plb
    ; the costs left are counted from the new head
    ldx.w #0
@cum:
    lda.w vram_queue_cum,x
    cmp.w #$FFFF
    beq +                   ; saturated stays saturated
    sec
    sbc.b tcc__r9+2
    sta.w vram_queue_cum,x
+   inx
    inx
    cpx.b tcc__r5
    bcc @cum
    lda.w vram_queue_cost
    cmp.w #$FFFF
    beq @done
    sec
    sbc.b tcc__r9+2
    sta.w vram_queue_cost
@done:
    rep #$20
    .ACCU 16
    stz.w vram_queue_sent   ; the publication is cancelled: no lag frame writes it now
    lda.w vram_queue_count
    plb
    plp
    rtl

.ENDS

;------------------------------------------------------------------------------
; void vramQueuePublish(void)
; void vramQueueClear(void)
;
; vramQueuePublish: the entries queued now may be sent on a lag frame by
; vramQueueFlushLag(). One 16-bit store of the count: a lag-frame NMI sees
; the publication before it or after it, never half of it.
; vramQueueClear: empties the queue; the publication first, so that a lag
; frame landing between the stores sends nothing.
;------------------------------------------------------------------------------
.SECTION ".text.vramQueuePublish" SUPERFREE

vramQueuePublish:
    php
    rep #$20
    .ACCU 16
    lda.l vram_queue_count
    sta.l vram_queue_published
    plp
    rtl

.ENDS

.SECTION ".text.vramQueueClear" SUPERFREE

vramQueueClear:
    php
    rep #$20
    .ACCU 16
    lda.w #0
    sta.l vram_queue_published  ; FIRST
    sta.l vram_queue_sent
    sta.l vram_queue_count
    sta.l vram_queue_cost
    plp
    rtl

.ENDS

;------------------------------------------------------------------------------
; u16 vramQueueFlushLag(u16 line)
;   6,s line (after php, phb)
; Returns the entries it sent.
;
; For the game's nmiSetLag() callback: sends, in order, the published
; entries not yet sent (from vram_queue_sent up to vram_queue_published)
; that end before scanline `line`, on DMA channel 7, and advances
; vram_queue_sent past them. It writes nothing else of the queue: not the
; count, not the cost, not the entries (the main thread may be in the
; middle of a push; vramQueuePush writes an entry before it counts it, so
; every entry below a published count is complete, and pushes after the
; publication write above it).
;
; Sends nothing when nothing is published, when the count is below the
; publication (emptied by hand: the entries there are not the published
; ones), when the screen is off by setScreenOff() (console_force_blanked:
; INIDISP cannot be read back; a REG_INIDISP written by hand or an HDMA to
; INIDISP is not seen), or outside the vertical blank (HVBJOY). The budget
; is vramQueueFlushUntil's: the lines left, 165 bytes each, less
; VRAM_QUEUE_LAG_COST for this routine up to its first DMA, against
; vram_queue_cum counted from the first entry not yet sent; the cut by
; halving, as there.
;
; Channel 7, not 0: the main thread may be in the middle of programming
; channel 0 (dmaCopyVram and every other main-thread DMA helper); channel 7
; belongs to the NMI handler (its OAM, text and dynamic sprite uploads, the
; Super FX present step), which never runs during this one, and no game
; may give it to HDMA (hdma.h). VMADD and VMAIN are not restored: VMAIN is
; left at $80, as the rest of the library leaves it, only when something
; was sent.
;------------------------------------------------------------------------------
.EQU VRAM_QUEUE_LAG_COST 184    ; bytes, the same measure: 1454 master cycles (luna, SlowROM)

.SECTION ".text.vramQueueFlushLag" SUPERFREE

vramQueueFlushLag:
    php
    phb
    pea.w $0000
    plb
    plb                     ; bank $00: the registers and the queue, both by `.w`
    rep #$30
    .ACCU 16
    .INDEX 16
    lda.w vram_queue_published
    bne +
    jmp @nothing            ; nothing published
+   cmp.w vram_queue_count
    beq +
    bcc +
    jmp @nothing            ; published more than queued: emptied by hand
+   cmp.l vram_queue_max
    beq +
    bcc +
    lda.l vram_queue_max    ; do not run past the arrays
+   sta.b tcc__r10+2        ; n: the entries that may go
    lda.w vram_queue_sent
    cmp.b tcc__r10+2
    bcc +
    jmp @nothing            ; all of them went already
+   sta.b tcc__r10          ; s: lo of the search
    sta.b tcc__r0h          ; s, kept
    sep #$20
    .ACCU 8
    lda.l console_force_blanked
    beq +
    jmp @nothing            ; setScreenOff(): the main thread may be writing VRAM
+   lda.w $4212
    bmi +
    jmp @nothing            ; HVBJOY: not in the vertical blank
+   lda.w $213F             ; STAT78: latch flag clear, OPVCT reads its low byte next
    lda.w $2137             ; SLHV: latch the counters
    lda.w $213D             ; OPVCT low
    xba
    lda.w $213D             ; OPVCT high: bit 8, the rest open bus
    and #$01
    xba
    rep #$20
    .ACCU 16
    inc a                   ; the line under way is not counted
    sta.b tcc__r9+2
    lda 6,s                 ; line
    sec
    sbc.b tcc__r9+2
    bcs +
    jmp @nothing            ; `line` already begun
+   bne +
    jmp @nothing
+   sta.b tcc__r9+2         ; n lines; 165 n = 33 (5 n)
    asl a
    asl a
    clc
    adc.b tcc__r9+2         ; 5 n
    sta.b tcc__r9+2
    asl a
    asl a
    asl a
    asl a
    asl a
    clc
    adc.b tcc__r9+2         ; 165 n (n <= 312: no carry)
    sec
    sbc.w #VRAM_QUEUE_LAG_COST
    bcs +
    jmp @nothing
+   sta.b tcc__r9+2         ; the budget, in bytes
    ; counted from cum[s - 1], the cost of what went before
    lda.b tcc__r10
    beq @based
    asl a
    tax
    lda.w vram_queue_cum-2,x
    clc
    adc.b tcc__r9+2
    bcc +
    lda.w #$FFFF
+   sta.b tcc__r9+2
@based:
    ; the cut: the largest k with cum[k - 1] <= budget (vramQueueFlushUntil's)
    lda.b tcc__r10+2
    asl a
    tax
    lda.w vram_queue_cum-2,x
    cmp.b tcc__r9+2
    bcc @all
    beq @all
    lda.b tcc__r10+2
    dec a
    sta.b tcc__r5           ; hi
    VRAM_QUEUE_CHARGE_SEARCH
@half:
    lda.b tcc__r10
    cmp.b tcc__r5
    bcs @cut                ; lo = hi
    clc
    adc.b tcc__r5
    inc a
    lsr a                   ; mid = (lo + hi + 1) / 2
    tay
    asl a
    tax
    lda.w vram_queue_cum-2,x
    cmp.b tcc__r9+2
    beq +
    bcs @over
+   sty.b tcc__r10          ; lo = mid
    bra @half
@over:
    dey
    sty.b tcc__r5           ; hi = mid - 1
    bra @half
@all:
    lda.b tcc__r10+2
    sta.b tcc__r10          ; k = n
@cut:
    lda.b tcc__r10
    cmp.b tcc__r0h
    beq @nothing            ; not even the next one fits
    asl a
    sta.b tcc__r9           ; end of what is sent, in bytes
    lda.b tcc__r0h
    asl a
    tax                     ; from the first entry not yet sent
    sep #$20
    .ACCU 8
    lda #$01
    sta.w $4370             ; channel 7: two registers, a word at a time
    lda #$18
    sta.w $4371             ; to VMDATAL
@entry:
    ldy.w vram_queue_size,x
    beq @next               ; 0 bytes would be 65,536 to the DMA: skip it
    sty.w $4375
    ldy.w vram_queue_addr,x
    sty.w $2116
    ldy.w vram_queue_src,x
    sty.w $4372
    lda.w vram_queue_step,x
    sta.w $2115
    lda.w vram_queue_bank,x
    sta.w $4374
    lda #$80
    sta.w $420B             ; channel 7 only
@next:
    inx
    inx
    cpx.b tcc__r9
    bcc @entry
    lda #$80
    sta.w $2115             ; VMAIN as the rest of the library leaves it
    rep #$20
    .ACCU 16
    lda.b tcc__r10
    sta.w vram_queue_sent   ; the one store to the queue
    sec
    sbc.b tcc__r0h          ; sent by this call
    plb
    plp
    rtl
@nothing:
    rep #$20
    .ACCU 16
    lda.w #0
    plb
    plp
    rtl

.ENDS

;------------------------------------------------------------------------------
; u16 vramQueuePush(const u8 *src, u16 addr, u16 size, u16 step)
;   12,s src (bank)   10,s src   8,s addr   6,s size   4,s step
; Returns 1, or 0 when the queue is full (nothing is noted).
; Adds size + VRAM_QUEUE_ENTRY_COST to vram_queue_cost, and notes the new
; total in vram_queue_cum for the entry.
;
; A function and not a macro: compiled, the five indexed stores of a macro
; reload the count and rebuild the index five times, and cost three times
; this call (measured, devtools/libbench).
;------------------------------------------------------------------------------
.SECTION ".text.vramQueuePush" SUPERFREE

vramQueuePush:
    rep #$30
    .ACCU 16
    .INDEX 16
    lda.w vram_queue_count
    cmp.l vram_queue_max
    bcc +
    inc.w vram_queue_refused
    lda.w #0
    rtl
+   asl a
    tax
    lda 10,s            ; src
    sta.w vram_queue_src,x
    lda 12,s            ; src (bank)
    sta.w vram_queue_bank,x
    lda 8,s             ; addr
    sta.w vram_queue_addr,x
    lda 6,s             ; size
    sta.w vram_queue_size,x
    clc
    adc.w #VRAM_QUEUE_ENTRY_COST
    bcs @sat
    adc.w vram_queue_cost
    bcc +
@sat:
    lda.w #$FFFF        ; saturated, never back through zero
+   sta.w vram_queue_cost
    sta.w vram_queue_cum,x  ; the cost up to this entry, for vramQueueFlushUntil
    lda 4,s             ; step
    sta.w vram_queue_step,x
    inc.w vram_queue_count
    lda.w #1
    rtl

.ENDS

;------------------------------------------------------------------------------
; u16 vramQueuePushWithin(const u8 *src, u16 addr, u16 size, u16 step, u16 budget)
;   14,s src (bank)   12,s src   10,s addr   8,s size   6,s step   4,s budget
; Returns 1 and notes the entry when vramQueueCost() + size +
; VRAM_QUEUE_ENTRY_COST <= budget and the queue has a free entry; returns 0
; and changes NOTHING otherwise (vram_queue_refused is not touched: a
; transfer that does not fit a budget is not a refusal, the caller tries
; again next frame). The budget is the caller's: the policy stays with it.
;------------------------------------------------------------------------------
.SECTION ".text.vramQueuePushWithin" SUPERFREE

vramQueuePushWithin:
    rep #$30
    .ACCU 16
    .INDEX 16
    lda 8,s             ; size
    clc
    adc.w #VRAM_QUEUE_ENTRY_COST
    bcs @no
    adc.w vram_queue_cost
    bcs @no
    cmp 4,s             ; budget
    beq +
    bcs @no             ; over the budget
+   lda.w vram_queue_count
    cmp.l vram_queue_max
    bcs @no             ; no free entry
    asl a
    tax
    lda 12,s            ; src
    sta.w vram_queue_src,x
    lda 14,s            ; src (bank)
    sta.w vram_queue_bank,x
    lda 10,s            ; addr
    sta.w vram_queue_addr,x
    lda 8,s             ; size
    sta.w vram_queue_size,x
    clc
    adc.w #VRAM_QUEUE_ENTRY_COST
    adc.w vram_queue_cost   ; cannot carry: the sum was checked against the budget
    sta.w vram_queue_cost
    sta.w vram_queue_cum,x
    lda 6,s             ; step
    sta.w vram_queue_step,x
    inc.w vram_queue_count
    lda.w #1
    rtl
@no:
    lda.w #0
    rtl

.ENDS

;------------------------------------------------------------------------------
; u16 vramQueuePushSprite(const u8 *src, u16 addr, u16 size_px)
;   10,s src (bank)   8,s src   6,s addr   4,s size_px
; Returns 1, or 0 when the strips do not all fit (nothing is noted) or
; size_px is under 8.
;
; One frame of a streamed sprite in one call: size_px / 8 strips of
; size_px * 4 bytes, 512 bytes apart in the sheet and 256 words apart in
; VRAM — the layout `opensnes-sprite sheet` writes (a 128-pixel-wide raster:
; 16 tiles a row, 32 bytes a tile at 4 bpp) and OBJ VRAM expects (issue
; #165).
;------------------------------------------------------------------------------
.SECTION ".text.vramQueuePushSprite" SUPERFREE

vramQueuePushSprite:
    rep #$30
    .ACCU 16
    .INDEX 16
    lda 4,s             ; size_px
    lsr a
    lsr a
    lsr a
    beq @no             ; under 8 pixels: no strip
    sta.b tcc__r9       ; strips left
    clc
    adc.w vram_queue_count
    cmp.l vram_queue_max
    beq +
    bcc +
@no:
    inc.w vram_queue_refused
    lda.w #0
    rtl
+   lda 4,s             ; size_px
    asl a
    asl a
    sta.b tcc__r9+2     ; bytes in a strip
    lda 8,s             ; src
    sta.b tcc__r10
    lda 6,s             ; addr
    sta.b tcc__r10+2
    lda.w vram_queue_count
    asl a
    tax
@strip:
    lda.b tcc__r10
    sta.w vram_queue_src,x
    clc
    adc.w #512          ; the next row of tiles in the sheet
    sta.b tcc__r10
    lda 10,s            ; src (bank)
    sta.w vram_queue_bank,x
    lda.b tcc__r10+2
    sta.w vram_queue_addr,x
    clc
    adc.w #256          ; the next row of tiles in VRAM
    sta.b tcc__r10+2
    lda.b tcc__r9+2
    sta.w vram_queue_size,x
    clc
    adc.w #VRAM_QUEUE_ENTRY_COST    ; 352 at most: no carry
    adc.w vram_queue_cost
    bcc +
    lda.w #$FFFF        ; saturated, never back through zero
+   sta.w vram_queue_cost
    sta.w vram_queue_cum,x  ; the cost up to this strip
    lda.w #$0080        ; VRAM_QUEUE_ROW
    sta.w vram_queue_step,x
    inx
    inx
    inc.w vram_queue_count
    dec.b tcc__r9
    bne @strip
    lda.w #1
    rtl

.ENDS

;------------------------------------------------------------------------------
; u16 vramQueuePushSpriteWithin(const u8 *src, u16 addr, u16 size_px, u16 budget)
;   12,s src (bank)   10,s src   8,s addr   6,s size_px   4,s budget
; vramQueuePushSprite() with the budget guard: notes every strip and returns
; 1 when vramQueueCost() + (size_px / 8) * (size_px * 4 +
; VRAM_QUEUE_ENTRY_COST) <= budget and the strips all fit in the queue;
; returns 0 and changes NOTHING otherwise, size_px under 8 included. Unlike
; vramQueuePushSprite, a refusal is not counted in vram_queue_refused (a
; frame that waits for the next one is not a full queue). The sum saturates
; to a refusal, never wraps. The budget is the caller's.
; Written apart from vramQueuePushSprite: that one saturates the cost and
; counts its refusals, this one refuses and counts nothing, so neither is the
; other with an argument fixed.
;------------------------------------------------------------------------------
.SECTION ".text.vramQueuePushSpriteWithin" SUPERFREE

vramQueuePushSpriteWithin:
    rep #$30
    .ACCU 16
    .INDEX 16
    lda 6,s             ; size_px
    lsr a
    lsr a
    lsr a
    beq @no             ; under 8 pixels: no strip
    sta.b tcc__r9       ; strips left
    clc
    adc.w vram_queue_count
    cmp.l vram_queue_max
    beq +
    bcs @no             ; the strips do not all fit
+   lda 6,s             ; size_px
    asl a
    bcs @no
    asl a
    bcs @no
    sta.b tcc__r9+2     ; bytes in a strip
    adc.w #VRAM_QUEUE_ENTRY_COST    ; carry clear here
    bcs @no
    sta.b tcc__r10      ; cost of a strip
    ldx.b tcc__r9
    lda.w vram_queue_cost
-   clc
    adc.b tcc__r10
    bcs @no             ; past $FFFF: over any budget
    dex
    bne -
    cmp 4,s             ; budget
    beq +
    bcs @no             ; over the budget
+   lda 10,s            ; src
    sta.b tcc__r10
    lda 8,s             ; addr
    sta.b tcc__r10+2
    lda.w vram_queue_count
    asl a
    tax
@strip:
    lda.b tcc__r10
    sta.w vram_queue_src,x
    clc
    adc.w #512          ; the next row of tiles in the sheet
    sta.b tcc__r10
    lda 12,s            ; src (bank)
    sta.w vram_queue_bank,x
    lda.b tcc__r10+2
    sta.w vram_queue_addr,x
    clc
    adc.w #256          ; the next row of tiles in VRAM
    sta.b tcc__r10+2
    lda.b tcc__r9+2
    sta.w vram_queue_size,x
    clc
    adc.w #VRAM_QUEUE_ENTRY_COST
    adc.w vram_queue_cost   ; cannot carry: the sum was checked against the budget
    sta.w vram_queue_cost
    sta.w vram_queue_cum,x  ; the cost up to this strip
    lda.w #$0080        ; VRAM_QUEUE_ROW
    sta.w vram_queue_step,x
    inx
    inx
    inc.w vram_queue_count
    dec.b tcc__r9
    bne @strip
    lda.w #1
    rtl
@no:
    lda.w #0
    rtl

.ENDS

