;==============================================================================
; OpenSNES DMA Functions (Assembly)
;
; These functions handle DMA transfers from ROM to VRAM/CGRAM.
;
; Source addresses are 24-bit far pointers. Since chantier A6 the compiler
; passes pointers as 4-byte Kl values, so every function here reads the
; source bank straight from the pointer's bank byte on the stack (see the
; per-function stack-layout comments) — data can live in ANY bank,
; including SUPERFREE sections the linker placed outside bank $00.
; No bank is assumed or hardcoded; see compiler/ABI.md for the layout.

.ifdef SA1
.include "memmap_sa1.inc"
.else
.ifdef HIROM
.include "memmap_hirom.inc"
.else
.include "memmap.inc"
.endif
.endif

.SECTION ".dma_asm" SUPERFREE

;------------------------------------------------------------------------------
; The screen-on check. A transfer made while the screen is on and outside
; VBlank writes nothing: the PPU ignores VRAM, CGRAM and OAM writes during
; active display, and the DMA reports no error. REG_INIDISP cannot be read
; back, so "screen on" is the shadow setScreenOn()/setScreenOff() keep
; (console_force_blanked); "in VBlank" is HVBJOY ($4212) bit 7, which can.
; A transfer that breaks the rule counts itself in dma_unsafe_count (the
; transfer still runs, as it always has) and fires WDM $02, the in-ROM
; assertion channel luna reports (its `--wdm-out`, a manifest's
; `wdm_empty`): the first transfer that would have been lost is found, not
; the garbage it leaves two screens later.
; Two checks. DMA_SCREEN_CHECK, at the start: the screen is on and VBlank is
; not. DMA_START, which writes MDMAEN: the transfer ran past the end of
; VBlank (started inside it, too big to fit) — the CPU is stopped until the
; DMA is over, so the HVBJOY read that follows the MDMAEN write sees the
; line the transfer ended on. The start check, when the screen is on, arms
; the end check (dma_end_armed) if VBlank is open and disarms it if it
; trips; the end check also reads the shadow, so with the screen off the
; flag is never written nor read; a trip at the end disarms too: a call
; counts once, however many passes it makes.
; Not seen: a single transfer longer than the active display (about 38 KB
; NTSC) that ends in the NEXT VBlank.
; Code that writes REG_INIDISP itself, not through setScreenOn()/Off(), leaves
; the shadow behind: it is reported on its next transfer outside VBlank.
; Cost in CPU cycles a call, both checks: screen off 15 at the start, then
; 17 (the DMA ended in VBlank) or 24 (outside it); screen on, in VBlank, 29
; then 17. libbench row `dma` (2 KB, screen off): +276 master cycles.
; Entered with an 16-bit accumulator, leaves it 16-bit.
;------------------------------------------------------------------------------
.MACRO DMA_SCREEN_CHECK
    sep #$20
    .ACCU 8
    lda.l console_force_blanked
    bne ++                  ; screen off: nothing to check, flag left alone
    lda.l $004212           ; HVBJOY: bit 7 = in VBlank
    bmi +                   ; in VBlank: arm the end check (A is non-zero)
    jsr dma_screen_trip
    lda #$00                ; counted: disarm
+   sta.l dma_end_armed
++  rep #$20
    .ACCU 16
.ENDM

;------------------------------------------------------------------------------
; Start the DMA of the channels in A (8-bit) and check its end. IRQs are
; masked from the MDMAEN write to the end of the check, so that an IRQ
; taken as the DMA ends cannot move the HVBJOY read past the end of VBlank
; (the NMI cannot be masked; it only comes at the start of a VBlank, so a
; transfer that meets it has crossed a whole active display). Leaves A
; 8-bit, clobbered. Balanced php/plp: the stack offsets after it are those
; before it.
;------------------------------------------------------------------------------
.MACRO DMA_START
    php
    sei
    sta.l $420B             ; MDMAEN: the CPU waits here until the DMA is over
    lda.l $004212           ; HVBJOY, on the line the transfer ended on
    bmi +                   ; still in VBlank: fine
    lda.l console_force_blanked
    bne +                   ; screen off: fine
    lda.l dma_end_armed     ; started in VBlank, screen on, not yet counted
    beq +
    jsr dma_end_trip
+   plp
.ENDM

;------------------------------------------------------------------------------
; void dmaCopyVram(u8 *source, u16 vramAddr, u16 size)
;
; Post-A6+A7 (v0.19.0): pointers are 4 bytes (24-bit address + 1 pad
; byte). cproc emits `pea.w :sym ; pea.w sym` at every call site, so the
; caller-pushed Kl pointer's high half carries the bank byte. dmaCopyVram
; reads it directly — no hardcoded bank 0, no `cmp #$80` heuristic, no
; need for the `loadGraphics()` ASM stubs that several pre-A6 examples
; shipped to bypass this routine.
;
; Stack layout (no PHP), cc65816 left-to-right push:
;   1-3,s   = return address (3 bytes from JSL)
;   4-5,s   = size                   (rightmost arg, pushed last)
;   6-7,s   = vramAddr
;   8-9,s   = source LOW (16-bit offset within bank)
;   10,s    = source bank byte       (low byte of Kl high half)
;   11,s    = pad                    (high byte of Kl high half, unused)
;------------------------------------------------------------------------------
dmaCopyVram:
    ; No php / plp: A is 16-bit on return, as C expects, and the index
    ; width is not touched (6 CPU cycles a call, 2026-10-09).
    rep #$20
    .ACCU 16
    DMA_SCREEN_CHECK
    lda 6,s                 ; vramAddr
    sta.l $2116             ; REG_VMADDL/H

    lda 4,s                 ; size
    sta.l $4305             ; DMA size

    lda 8,s                 ; source LOW (16-bit offset within bank)
    sta.l $4302             ; DMA source address

    sep #$20
    .ACCU 8
    lda #$80
    sta.l $2115             ; REG_VMAIN: increment after high byte write

    lda 10,s                ; source bank byte (Kl high half low byte)
    sta.l $4304             ; DMA source bank

    lda #$18
    sta.l $4301             ; Destination: VMDATAL ($2118)

    lda #$01
    sta.l $4300             ; DMA mode: 2-register write (word)
    DMA_START               ; channel 0 (the same $01)

    rep #$20
    .ACCU 16
    rtl

;------------------------------------------------------------------------------
; void dmaCopyCGram(u8 *source, u16 startColor, u16 size)
;
; Post-A6+A7: bank byte read from the Kl pointer's high half — same fix
; as dmaCopyVram. Palette data in any bank now copies correctly.
;
; Stack layout (after PHP), cc65816 left-to-right push:
;   5-6,s   = size (rightmost arg, pushed last)
;   7-8,s   = startColor
;   9-10,s  = source LOW
;   11,s    = source bank byte (Kl high half low byte)
;   12,s    = pad
;------------------------------------------------------------------------------
dmaCopyCGram:
    php

    rep #$20
    .ACCU 16
    DMA_SCREEN_CHECK
    sep #$20
    .ACCU 8
    lda 7,s                 ; startColor (low byte = color index)
    sta.l $2121             ; REG_CGADD

    rep #$20
    .ACCU 16
    lda 5,s                 ; size
    sta.l $4305             ; DMA size

    lda 9,s                 ; source LOW
    sta.l $4302             ; DMA source address

    sep #$20
    .ACCU 8
    lda 11,s                ; source bank byte (Kl high half low byte)
    sta.l $4304             ; DMA source bank

    lda #$00
    sta.l $4300             ; DMA mode: 1-register write (byte)

    lda #$22
    sta.l $4301             ; Destination: CGDATA ($2122)

    lda #$01
    DMA_START               ; channel 0

    plp
    rtl

;------------------------------------------------------------------------------
; void dmaCopyOam(u8 *source, u16 size)
;
; Stack layout (after PHP):
;   5-6,s = size (rightmost arg)
;   7-8,s = source (leftmost arg)
;------------------------------------------------------------------------------
dmaCopyOam:
    php

    rep #$20
    .ACCU 16
    DMA_SCREEN_CHECK
    lda #$0000
    sta.l $2102             ; REG_OAMADDL/H: OAM address = 0

    lda 5,s                 ; size
    sta.l $4305             ; DMA size

    lda 7,s                 ; source address
    sta.l $4302             ; DMA source address

    sep #$20
    .ACCU 8
    lda 9,s                 ; source bank: the far pointer's own (7-10,s). Was a
                            ; literal $7E, so a const OAM table in ROM was
                            ; read from work RAM instead (fixed 2026-09-20).
                            ; oamMemory's bank byte is $00 = the WRAM mirror.
    sta.l $4304             ; DMA source bank

    lda #$00
    sta.l $4300             ; DMA mode: 1-register write

    lda #$04
    sta.l $4301             ; Destination: OAMDATA ($2104)

    lda #$01
    DMA_START               ; channel 0

    plp
    rtl

;------------------------------------------------------------------------------
; void dmaCopyVramMode7(u8 *tilemap, u16 tilemapSize, u8 *tiles, u16 tilesSize)
;
; Loads Mode 7 interleaved data to VRAM. Mode 7 stores tilemap in VRAM low
; bytes and tile pixels in VRAM high bytes. Performs two DMA transfers:
;   1. Tilemap → VMDATAL (VMAIN=$00, increment after low byte write)
;   2. Tiles   → VMDATAH (VMAIN=$80, increment after high byte write)
;
; VRAM destination is always $0000 (Mode 7 uses the full 32K word space).
; Must be called during forced blank (INIDISP=$80) or VBlank.
;
; Source banks are read from the far pointers' bank bytes (9,s and 15,s
; below) — no address-range heuristic.
;
; Stack layout (after PHP):
; A6+A7 chantier — post-A6 layout (cproc passes 4-byte pointers):
;   5-6,s   = tilesSize (rightmost arg)
;   7-8,s   = tiles low 16
;   9,s     = tiles bank byte
;   10,s    = pad
;   11-12,s = tilemapSize
;   13-14,s = tilemap low 16
;   15,s    = tilemap bank byte
;   16,s    = pad
;------------------------------------------------------------------------------
dmaCopyVramMode7:
    php
    rep #$20                ; 16-bit accumulator
    .ACCU 16
    DMA_SCREEN_CHECK

    ; Step 1: Load tilemap to VRAM low bytes (VMDATAL)
    lda #$0000
    sta.l $2116             ; VMADDR = $0000

    sep #$20                ; 8-bit accumulator
    .ACCU 8
    lda #$00
    sta.l $2115             ; VMAIN = 0 (increment after low byte write)
    sta.l $4300             ; DMA mode 0 (1 byte, A→B) — A is still $00
    lda #$18                ; B-bus = $2118 (VMDATAL)
    sta.l $4301

    rep #$20
    .ACCU 16
    lda 13,s                ; tilemap low 16
    sta.l $4302             ; DMA source address
    lda 11,s                ; tilemapSize
    sta.l $4305             ; DMA transfer size

    sep #$20
    .ACCU 8
    lda 15,s                ; tilemap bank byte (post-A6)
    sta.l $4304             ; DMA source bank

    lda #$01
    DMA_START               ; channel 0

    ; Step 2: Load tile pixels to VRAM high bytes (VMDATAH)
    rep #$20
    .ACCU 16
    lda #$0000
    sta.l $2116             ; VMADDR = $0000

    sep #$20
    .ACCU 8
    lda #$80
    sta.l $2115             ; VMAIN = $80 (increment after high byte write)
    lda #$00
    sta.l $4300             ; DMA mode 0
    lda #$19                ; B-bus = $2119 (VMDATAH)
    sta.l $4301

    rep #$20
    .ACCU 16
    lda 7,s                 ; tiles low 16
    sta.l $4302             ; DMA source address
    lda 5,s                 ; tilesSize
    sta.l $4305             ; DMA transfer size

    sep #$20
    .ACCU 8
    lda 9,s                 ; tiles bank byte (post-A6)
    sta.l $4304             ; DMA source bank

    lda #$01
    DMA_START               ; channel 0

    ; Restore VMAIN for normal word access (already $80)

    plp
    rtl

;------------------------------------------------------------------------------
; void dmaCheckScreen(void)   (for the DMA that dma.c starts itself)
;------------------------------------------------------------------------------
dmaCheckScreen:
    php
    rep #$20
    .ACCU 16
    DMA_SCREEN_CHECK
    plp
    rtl

; The end check of dma.c's fill passes: starts channel 0 and checks the end.
dmaStartCheckEnd:
    php
    sep #$20
    .ACCU 8
    lda #$01
    DMA_START
    plp
    rtl

; The failing paths, shared; reached by jsr with an 8-bit accumulator.
; dma_end_trip disarms the end check, so a call counts once.
dma_end_trip:
    lda #$00
    sta.l dma_end_armed
dma_screen_trip:
    rep #$20
    .ACCU 16
    inc.w dma_unsafe_count
    sep #$20
    .ACCU 8
    .db $42, $02            ; WDM $02: a DMA made with the screen on, outside VBlank
    rts


;------------------------------------------------------------------------------
; void clearNmiFlag(void)
;
; Reads REG_RDNMI ($4210) to clear the pending NMI flag.
; This is needed because the C compiler optimizes away volatile reads
; when the result is discarded.
;------------------------------------------------------------------------------
clearNmiFlag:
    php
    sep #$20
    .ACCU 8
    lda.l $4210             ; Read REG_RDNMI to clear flag
    plp
    rtl

;------------------------------------------------------------------------------
; void clearIrqFlag(void)
;
; Reads REG_TIMEUP ($4211) to drop a latched H/V timer IRQ. Same rationale
; as clearNmiFlag: the acknowledge is a READ whose value is discarded, so
; it lives in ASM rather than relying on a discarded C volatile read.
;------------------------------------------------------------------------------
clearIrqFlag:
    php
    sep #$20
    .ACCU 8
    lda.l $4211             ; Read REG_TIMEUP to clear a pending IRQ
    plp
    rtl

;------------------------------------------------------------------------------
; void unmaskIrq(void)
;
; Clears the CPU I flag. crt0 boots with SEI and nothing else ever CLIs;
; irqEnable() calls this so H/V timer IRQs can actually be taken.
;------------------------------------------------------------------------------
unmaskIrq:
    cli
    rtl

.ENDS

;------------------------------------------------------------------------------
; void dmaTransfer(u8 channel, u8 mode, const u8 *src, u8 destReg, u16 size)
;
; Programs one channel and starts it. Written in assembly (it was C until
; 0.57): the C computed every register address from the channel at run time
; and shifted the far pointer as a u32. libbench row `dmasmall` (16 bytes to
; the WRAM port, call and arguments included): 5 696 master cycles a call in
; C, 1 594 here, of which about 930 inside the function. No screen check:
; it writes any B-bus register, the WRAM port ($2180) included, as the C
; version did. Its own section, so a ROM that never calls it does not link it.
;
; Stack layout (no PHP), cc65816 left-to-right push:
;   1-3,s   = return address (3 bytes from JSL)
;   4-5,s   = size                   (rightmost arg, pushed last; 0 = 65536)
;   6-7,s   = destReg                (low byte)
;   8-9,s   = src LOW (16-bit offset within bank)
;   10,s    = src bank byte          (low byte of Kl high half)
;   11,s    = pad
;   12-13,s = mode                   (low byte)
;   14-15,s = channel                (low byte; above 7: nothing is done)
;
; Leaves A 16-bit; the index width is not touched (X and Y hold values below
; 256 in either width). Clobbers A, X, Y.
;------------------------------------------------------------------------------
.SECTION ".text.dmaTransfer" SUPERFREE

dmaTransfer:
    rep #$20
    .ACCU 16
    lda 14,s                ; channel
    and.w #$00FF
    cmp.w #$0008
    bcs @refused            ; channel > 7: nothing is written
    tax
    lda.l dma_channel_bit,x ; low byte: 1 << channel
    tay
    txa
    asl a
    asl a
    asl a
    asl a
    tax                     ; X = channel * 16: the $43x0 registers
    lda 8,s                 ; src LOW (16-bit offset within bank)
    sta.l $004302,x         ; A1TxL/H
    lda 4,s                 ; size
    sta.l $004305,x         ; DASxL/H
    sep #$20
    .ACCU 8
    lda 10,s                ; src bank byte (Kl high half low byte)
    sta.l $004304,x         ; A1Bx
    lda 12,s                ; mode
    sta.l $004300,x         ; DMAPx
    lda 6,s                 ; destReg
    sta.l $004301,x         ; BBADx
    tya                     ; 1 << channel (8-bit transfer: B untouched)
    sta.l $00420B           ; MDMAEN: the CPU waits here until the DMA is over
    rep #$20
    .ACCU 16
@refused:
    rtl

dma_channel_bit:
    .db $01, $02, $04, $08, $10, $20, $40, $80, $00   ; the pad: the 16-bit read of entry 7

.ENDS
