;==============================================================================
; OpenSNES Map Engine
;==============================================================================
;
; Scrolling tilemap engine for Mode 1 backgrounds using metatiles.
; Provides hardware-efficient incremental VRAM updates during VBlank.
;
; Based on: PVSnesLib map engine by Alekmaul
; Original: undisbeliever's castle_platformer
; License: zlib (compatible with MIT)
;
;------------------------------------------------------------------------------
; C1 AUDIT VERDICT (2026-07-19): KEEP AS ASM — benchmark-backed.
;
; This module's essence is bulk buffer manipulation in a BANK $7E
; RAMSECTION (~10 KB: metatile defs 4K, properties 2K, row LUT 1K,
; tilemap buffer 2K+) — deliberately ABOVE the C-visible WRAM mirror
; ($0000-$1FFF, constraint B2). The ASM reaches it at 5-6 cycles per
; access via the DB register (phb / lda #$7e / pha / plb); compiled C
; must go through 4-byte far pointers ([tcc__r9] indirect, ~13
; cycles). Measured on the LIGHTEST far path (mapGetMetaTile, 2 far
; reads): ASM 208 cyc vs C far-model 277 (+33 %) — already past the
; audit's +10 % rule before touching the buffer loops, which do
; dozens of $7E accesses per streamed column/row on the
; VBlank-adjacent path. Numbers + method:
; .claude/notes/chantiers/c1_asm_audit.md.
;
; INTERNAL INVARIANTS (read before editing):
; - DB discipline: every function that touches the $7E state sets
;   DB=$7E (or the map-data bank read from maptile_L1b) and restores
;   it before returning. C callers arrive with DB=$00 — reading the
;   $7E symbols with an absolute,X and the caller's DB is the #103
;   open-bus bug class; use `.l` long addressing or set DB.
; - map_cam_x/map_cam_y live in the BANK 0 section (C-accessible on purpose);
;   everything else is bank $7E — do not move symbols between the two
;   sections without auditing every access mode.
; - mapVblank runs INSIDE the NMI handler: VBlank budget applies
;   (~211 cyc idle, more when a column/row is pending) and it must
;   not touch the WRAM data port ($2180-83, nmi_audit.md).
; - After any rep/sep: explicit .ACCU/.INDEX markers (WLA-DX loses
;   tracking after branch merges — lint-enforced).
; - Args are cc65816 left-to-right; stack maps are per-function
;   comments, verified by the ABI lint (no skip-file marker here).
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

;------------------------------------------------------------------------------
; Constants
;------------------------------------------------------------------------------

.DEFINE MAP_BG1_ADR     $6800

.EQU REG_BG1HOFS        $210D
.EQU REG_BG1VOFS        $210E
.EQU REG_BG2HOFS        $210F
.EQU REG_BG2VOFS        $2110

.DEFINE MAP_MAXROWS     256*2               ; Maximum number of rows in a map
.DEFINE MAP_MAXMTILES   512                 ; sizes the tables below; the 10-bit
                                            ; map entry indexes 1024 tiles of one word

.DEFINE MAP_SCRLR_SCRL  128                 ; Screen position to begin scroll left & right
.DEFINE MAP_SCRUP_SCRL  80                  ; Screen position to begin scroll up & down

.DEFINE MAP_MTSIZE      8                   ; Size of metatiles (8pix)
.DEFINE MAP_DISPW       32                  ; 256/8
.DEFINE MAP_DISPH       28                  ; 224/8 -> default SNES screen for scrolling

.DEFINE MAP_UPD_HORIZ   $01
.DEFINE MAP_UPD_POSIT   $02
.DEFINE MAP_UPD_VERT    $80
.DEFINE MAP_UPD_WHOLE   $FF

.DEFINE MAP_OPT_1WAY    $01
.DEFINE MAP_OPT_BG2     $02

;------------------------------------------------------------------------------
; Metatile structure
;------------------------------------------------------------------------------

.STRUCT metatiles_t
topleft                 DSW MAP_MAXMTILES*4 ; one tilemap word per tile id; ids 0-1023 used
.ENDST

;------------------------------------------------------------------------------
; RAM - Bank $00 (scroll/display offsets, C-accessible)
;------------------------------------------------------------------------------

.RAMSECTION ".map_bank00" BANK 0 SLOT 1

dispxofs_L1             DW                  ; X scroll offset of layer 1
dispyofs_L1             DW                  ; Y scroll offset of layer 1

bgvvramloc_L1           DW                  ; VRAM word address to store vertical buffer
bgleftvramlocl_L1       DW                  ; VRAM word address for horizontal buffer (left tilemap)
bgrightvramlocr_L1      DW                  ; VRAM word address for horizontal buffer (right tilemap)

map_cam_x                   DW                  ; x Position of the screen (C-accessible)
map_cam_y                   DW                  ; y Position of the screen (C-accessible)

.ENDS

;------------------------------------------------------------------------------
; RAM - Bank $7E (bulk data, NOT C-accessible)
;------------------------------------------------------------------------------

.RAMSECTION ".map_bank7e" BANK $7E SLOT 2

metatiles INSTANCEOF metatiles_t            ; entry for each metatile definition

metatilesprop           DSW MAP_MAXMTILES*2 ; tiles properties (block, spike, fire)

mapwidth                DW                  ; Width of the map in pixels
mapheight               DW                  ; Height of the map in pixels

maxx_pos                DW                  ; Maximum value of map_cam_x
maxy_pos                DW                  ; Maximum value of map_cam_y

maptile_L1b             DB                  ; map layer 1 tiles bank address
maptile_L1d             DW                  ; map layer 1 tiles data address

mapadrrowlut            DSW MAP_MAXROWS     ; address of each row for fast computation
maprowsize              DW                  ; size of 1 row regarding map

bg_L1                   DSW 32*32           ; Buffer for display layer 1
bgvertleftbuf_L1        DSW 32              ; Vertical tile update buffer

mapvisibletopleftidx    DW                  ; Tile index for top left of visible display
mapvisibletopleftxpos   DW                  ; Pixel X of mapvisibletopleftidx
mapvisibletopleftypos   DW                  ; Pixel Y of mapvisibletopleftidx

mapdisplaydeltax        DW                  ; Pixel X for tile 0,0 of SNES tilemap
mapdisplaydeltay        DW                  ; Pixel Y for tile 0,0 of SNES tilemap

mapcolidx               DW                  ; Topmost tile updated in vertical buffer
maprowidx               DW                  ; Leftmost tile updated in horizontal buffer
mapcolmetatileofs       DW                  ; Tile offset for vertical update
maprowmetatileofs       DW                  ; VRAM offset for horizontal update

mapendloop              DW                  ; Ending position of draw loop

mapvtop                 DW                  ; VRAM offset of the column's top row (c0 * 32)
mapvlen1                DW                  ; bytes of the column sent from row c0 down
mapvlen2                DW                  ; bytes sent from row 0 after the wrap (0: none)

mapupdbuf               DB                  ; State of buffer update
mapdirty                DB                  ; 1 if map needs full redraw

maptmpvalue             DW                  ; Temporary value (tile flipping, etc.)

mapoptions              DB                  ; Map options (1-way scroll, BG2 mode)

.ENDS

;==============================================================================
; CODE SECTION 0 - Core map functions
;==============================================================================

.SECTION ".maps0_text" SUPERFREE

.accu 16
.index 16
.16bit

;------------------------------------------------------------------------------
; void mapUpdateCamera(u16 xpos, u16 ypos)
;------------------------------------------------------------------------------
mapUpdateCamera:
    php
    phb

    sep #$20
    .ACCU 8
    lda #$7e
    pha
    plb

    ; cproc L-to-R: ypos(p2) SP+6, xpos(p1) SP+8
    rep #$20
    .ACCU 16
    lda 8,s                                 ; xpos (param 1)
    sec
    sbc.l map_cam_x
    cmp #(256-MAP_SCRLR_SCRL)
    bmi _muc2

    lda 8,s
    sec
    sbc    #(256-MAP_SCRLR_SCRL)
    cmp.l maxx_pos
    bcc _muc1
    lda.l maxx_pos
_muc1:
    sta.l map_cam_x
    brl _muc4

_muc2:
    sep #$20
    .ACCU 8
    lda mapoptions
    and #MAP_OPT_1WAY
    rep #$20
    .ACCU 16
    bne _muc4

    cmp #MAP_SCRLR_SCRL
    bpl _muc4
    lda 8,s
    sec
    sbc #MAP_SCRLR_SCRL
    bpl _muc22
    lda #$0

_muc22:
    sta.l map_cam_x

_muc4:
    lda 6,s                                 ; ypos (param 2)
    sec
    sbc.l   map_cam_y
    cmp #(224-MAP_SCRUP_SCRL)
    bmi _muc6

    lda 6,s
    sec
    sbc    #(224-MAP_SCRUP_SCRL)
    cmp.l maxy_pos
    bcc _muc5
    lda.l maxy_pos
_muc5:
    sta.l map_cam_y
    brl _mucend

_muc6:
    cmp #MAP_SCRUP_SCRL
    bpl _mucend
    lda 6,s
    sec
    sbc    #MAP_SCRUP_SCRL
    bpl _muc62
    lda #$0

_muc62:
    sta.l map_cam_y

_mucend:
    plb
    plp
    rtl

;------------------------------------------------------------------------------
; void mapLoad(u8 *layer1map, u8 *layertiles, u8 *tilesprop)
;
; A6+A7 chantier — post-A6: cproc passes 4-byte pointers (24-bit addr + pad).
; Stack layout (after php/phb/phx/phy = 6 saves + 3-byte JSL return):
;   SP+10..11 = tilesprop  low 16
;   SP+12     = tilesprop  bank byte
;   SP+13     = pad
;   SP+14..15 = layertiles low 16
;   SP+16     = layertiles bank byte
;   SP+17     = pad
;   SP+18..19 = layer1map  low 16
;   SP+20     = layer1map  bank byte
;   SP+21     = pad
;------------------------------------------------------------------------------
mapLoad:
    php
    phb

    phx
    phy

    ; Set DB to layer1map's bank so subsequent `lda 0,x` (X = layer1map low
    ; 16) reads from the correct bank. Also store the bank byte into
    ; maptile_L1b for later use. A map in the low WRAM mirror (bank
    ; $00-$3F / $80-$BF, address below $2000: plain C RAM) is kept as bank
    ; $7E, the same bytes: the engine reads whole rows and one row past the
    ; screen, and through bank $00 a read past $1FFF would reach the I/O
    ; registers at $2100+ (reading some of them has side effects).
    rep #$20
    .ACCU 16
    lda 18,s                                ; layer1map low 16 (param 1)
    cmp.w #$2000                            ; carry set: not in the low mirror
    sep #$20
    .ACCU 8
    lda 20,s                                ; layer1map bank byte
    bcs _mlmapbank
    bit #$40
    bne _mlmapbank                          ; banks $40-$7F / $C0-$FF: no mirror
    lda #$7E
_mlmapbank:
    pha
    plb
    sta.l maptile_L1b

    rep #$20
    .ACCU 16
    lda 18,s                                ; layer1map low 16 (param 1)
    tax
    lda 0,x                                 ; get mapwidth (DB:X)
    sta.l mapwidth
    lda 2,x                                 ; get mapheight
    sta.l mapheight

    lda #0
    sta.l map_cam_x
    sta.l map_cam_y

    lda 18,s                                ; layer1map low 16 again
    clc
    adc.w #0006                             ; add width, height and size
    sta.l maptile_L1d

    ; The two tables, each copied whole (4096 and 2048 bytes) by
    ; _mapLoadTable: by DMA from ROM, by the CPU from WRAM.
    lda 14,s                                ; layertiles low 16 (param 2)
    sta.b tcc__r0
    lda 16,s                                ; layertiles bank byte (+ pad)
    sta.b tcc__r0+2
    ldx.w #MAP_MAXMTILES*4*2                ; metatile max are 4 x 8x8
    ldy.w #metatiles
    jsr _mapLoadTable

    rep #$30
    .ACCU 16
    .INDEX 16
    lda 10,s                                ; tilesprop low 16 (param 3)
    sta.b tcc__r0
    lda 12,s                                ; tilesprop bank byte (+ pad)
    sta.b tcc__r0+2
    ldx.w #MAP_MAXMTILES*2*2
    ldy.w #metatilesprop
    jsr _mapLoadTable

    sep #$20
    .ACCU 8
    lda #$0
    pha
    plb

    stz.w dispxofs_L1
    stz.w dispyofs_L1

    lda #$0
    sta.l mapupdbuf
    sta.l mapdirty
    sta.l mapoptions

    rep #$31
    .ACCU 16
    .INDEX 16
    lda.l mapwidth
    adc #MAP_MTSIZE - 1                     ; carry clear from REP
    lsr
    lsr
    and #$FFFE
    sta.l maprowsize

    ; Clamp like the height below (2026-09-20): a map narrower than the
    ; screen gave maxx_pos = $FFxx, and mapUpdateCamera's unsigned compare
    ; then let map_cam_x run off the right edge of the map.
    lda.l mapwidth
    cmp.w #256
    bcs _mini0
    lda #256
_mini0:
    sec
    sbc #256
    sta.l maxx_pos

    lda.l mapheight
    cmp.w #224
    bcs _mini1
    lda #224

_mini1:
    sec
    sbc #224
    sta.l maxy_pos

    lda #MAP_MAXROWS
    tay
    lda    #0
    ldx    #0

_mini2:
    sta.l mapadrrowlut,x
    clc
    adc.l maprowsize
    inx
    inx
    dey
    bne _mini2

    ply
    plx
    plb

    ; mapLoad calls mapRefreshAll, then flushes VRAM directly (screen is off)
    jsl mapRefreshAll

    ; --- Direct VRAM flush (screen MUST be off during mapLoad) ---
    ; DMA the entire bg_L1 buffer to VRAM immediately, so callers don't
    ; need the mapUpdate+WaitForVBlank+mapVblank workaround.
    sep #$20
    .ACCU 8
    lda #$80
    sta.l $2115                     ; VMAIN: word increment

    rep #$20
    .ACCU 16
    ldx #MAP_BG1_ADR
    stx $2116                      ; VRAM destination

    ldx #bg_L1.w
    stx $4302                      ; Source address
    sep #$20
    .ACCU 8
    lda #:bg_L1
    sta.l $4304                    ; Source bank ($7E)

    ldx #$1801
    stx $4300                      ; DMA mode: word write to $2118

    rep #$20
    .ACCU 16
    ldy #32 * 32 * 2               ; 2048 bytes (left page)
    sty $4305

    sep #$20
    .ACCU 8
    lda #$01
    sta.l $420B                    ; Start DMA

    ; Also flush the vertical buffer (right page edge column)
    lda #$81                        ; VMAIN: increment by 32 (vertical)
    sta.l $2115

    rep #$20
    .ACCU 16
    ldx.w bgvvramloc_L1
    stx $2116

    ldx #bgvertleftbuf_L1.w
    stx $4302
    sep #$20
    .ACCU 8
    lda #:bgvertleftbuf_L1
    sta.l $4304

    ldx #$1801
    stx $4300

    rep #$20
    .ACCU 16
    ldy #32 * 2                    ; 64 bytes (one column)
    sty $4305

    sep #$20
    .ACCU 8
    lda #$01
    sta.l $420B

    ; Clear update flag — VRAM is already current
    lda #$0
    sta.l mapupdbuf

    plp
    rtl

;------------------------------------------------------------------------------
; _mapLoadTable (internal, mapLoad): copy one table into bank $7E
; In: tcc__r0 = source address (low 16), tcc__r0+2 = its bank byte,
;     X = byte count, Y = destination address in bank $7E; A/X/Y 16-bit.
; Out: A/X/Y clobbered, A 8- or 16-bit; DB kept; DMA channel 0 used.
;
; The console cannot DMA from WRAM into the WRAM data port ($2180): with a
; source in WRAM nothing is written. So a source in WRAM is copied by the
; CPU with MVN, whose banks are immediates: $7E and $7F each have theirs, and
; the low mirror (bank $00-$3F / $80-$BF, address below $2000, plain C RAM)
; is read through $7E, the same bytes, so that the fixed-size read past a
; short array stays in WRAM instead of reaching the I/O registers at $2100+.
; Any other source (ROM, SRAM) keeps the DMA. Measured on luna (profile of
; testing/fixtures/libtests): MVN costs 53.6 master clocks a byte against the
; DMA's 8, so both tables from WRAM (6144 bytes) take 329 000 master clocks
; instead of 49 000: 280 000 more, 0.78 of an NTSC frame, at load time only
; (the screen is off).
;------------------------------------------------------------------------------
_mapLoadTable:
    .ACCU 16
    .INDEX 16
    phb
    lda.b tcc__r0
    cmp.w #$2000                            ; carry set: not in the low mirror
    sep #$20
    .ACCU 8
    lda.b tcc__r0+2
    bcs +
    bit #$40
    bne +                                   ; banks $40-$7F / $C0-$FF: no mirror
    lda #$7E                                ; the low mirror, read through $7E
+   cmp #$7E
    beq _mlt7e
    cmp #$7F
    beq _mlt7f

    ; not WRAM: DMA A->B, fixed B address $80 (WMDATA)
    sta.l $4304
    lda #$7E
    sta.l $2183
    rep #$20
    .ACCU 16
    lda.b tcc__r0
    sta.l $4302
    txa
    sta.l $4305
    tya
    sta.l $2181
    lda.w #$8000                            ; $4300 = $00, $4301 = $80
    sta.l $4300
    sep #$20
    .ACCU 8
    lda #$01
    sta.l $420B
    plb
    rts

_mlt7e:
    rep #$20
    .ACCU 16
    txa
    dec a                                   ; MVN moves A + 1 bytes
    ldx.b tcc__r0
    mvn $7E, $7E                            ; WLA-DX: mvn src_bank, dst_bank
    plb
    rts

_mlt7f:
    rep #$20
    .ACCU 16
    txa
    dec a
    ldx.b tcc__r0
    mvn $7F, $7E
    plb
    rts

;------------------------------------------------------------------------------
; mapRefreshAll - internal: rebuild entire visible tilemap in bg_L1
;------------------------------------------------------------------------------
mapRefreshAll:
    php
    phb

    sep #$20
    .ACCU 8
    lda #$7e
    pha
    plb

_mapRefreshAll1:
    phx
    phy

    rep #$30
    .ACCU 16
    .INDEX 16
    lda.l map_cam_y
    lsr
    lsr
    and #$FFFE
    tax

    lda.l map_cam_x
    lsr
    lsr
    and #$FFFE
    clc
    adc mapadrrowlut,x
    sta mapvisibletopleftidx

    clc
    adc.w mapadrrowlut+MAP_DISPH*2
    clc
    adc #(MAP_DISPW*2)-2
    tax

    lda #(MAP_DISPH+1)*1*32*2-2
_mapDAS:
    tay
    sec
    sbc #64
    sta mapendloop

_mapDAS1:
    phx
    lda maptile_L1d
    clc
    adc 1,s
    tax

    phb
    sep #$20
    .ACCU 8
    lda maptile_L1b                         ; DB = layer1map's bank (B1: was #$00,
    pha                                     ; hardcoded bank $00; now honours the
    plb                                     ; pointer's bank so the map can live
    rep #$20                                ; outside bank $00)
    .ACCU 16
    lda 0,x
    plb

    pha
    and #$03FF
    asl a
    tax
    lda.l metatiles.topleft,x
    sta.w maptmpvalue
    pla
    and #$C000
    ora maptmpvalue

    sta.w bg_L1, y
    plx

    dex
    dex
    dey
    dey

    cpy mapendloop
    bne _mapDAS1

    txa
    sec
    sbc.l maprowsize
    clc
    adc #MAP_DISPW*2
    tax

    tya
    bmi _mapDAS2
    brl _mapDAS

_mapDAS2:
    lda.l map_cam_x
    and.w #$FFFF - (MAP_MTSIZE - 1)
    sta.l mapdisplaydeltax
    sta.l mapvisibletopleftxpos

    lda.l map_cam_y
    and.w #$FFFF - (MAP_MTSIZE - 1)
    sta.l mapdisplaydeltay
    sta.l mapvisibletopleftypos

    lda.l map_cam_x
    and.w #(MAP_MTSIZE - 1)
    sta.l dispxofs_L1

	lda.l map_cam_y
	and.w #(MAP_MTSIZE - 1)
	dec a
	sta.l dispyofs_L1

    stz mapcolidx
    stz maprowidx
    stz mapcolmetatileofs
    stz maprowmetatileofs

    lda.l mapvisibletopleftidx
    clc
    adc #(MAP_DISPW + 1) * 2
    jsr _ProcessVerticalBuffer
    lda #MAP_BG1_ADR + 32 * 32
    sta.l bgvvramloc_L1

    sep    #$20
    .ACCU 8
    lda #MAP_UPD_WHOLE
    sta.l mapupdbuf

    lda #$0
    sta.l mapdirty

    ply
    plx

    plb
    plp
    rtl

;------------------------------------------------------------------------------
; _ProcessHorizontalBuffer (internal): the new row, 33 entries
; A = tile index (bytes) of the leftmost displayed tile; DB = $7E
;
; Entry m (0-32) is the map word at maptile_L1d + A + 2m, expanded through
; metatiles and written to byte (maprowidx + 2m) & $7F of the 64-entry ring at
; bg_L1. The ring's wrap is resolved here, not per entry: the row is one or two
; runs of consecutive bytes, each walked by _hrun with Y counting down to 0 on
; long pointers biased to the run's start (source and destination advance by
; the same 2 bytes, so one index serves both). 302 mclk an entry against 911
; for the loop of 2026-11-10, which switched the data bank and recomputed the
; source address per entry (devtools/libbench, row maprow).
; Scratch: tcc__r0 the entry, tcc__r1 (3 bytes) the source, tcc__r2 (3 bytes)
; the destination, tcc__r3 the first run's length in bytes.
;------------------------------------------------------------------------------
_ProcessHorizontalBuffer:
    clc
    adc maptile_L1d
    sta.b tcc__r1                           ; source of the first run
    lda.w #bg_L1
    sta.b tcc__r2                           ; destination, before the offset
    sep #$20
    .ACCU 8
    lda maptile_L1b
    sta.b tcc__r1+2
    lda #:bg_L1
    sta.b tcc__r2+2
    rep #$20
    .ACCU 16
    lda maprowidx
    and.w #$007E                            ; the ring byte of entry 0
    tax
    clc
    adc.b tcc__r2
    sta.b tcc__r2
    txa
    eor.w #$FFFF
    sec
    adc.w #128                              ; bytes from entry 0 to the wrap
    cmp.w #(MAP_DISPW + 1) * 2 + 1
    bcc +
    lda.w #(MAP_DISPW + 1) * 2              ; no wrap: one run of 33
+   sta.b tcc__r3
    tay
    dey
    dey
    jsr _hrun
    lda.w #(MAP_DISPW + 1) * 2
    sec
    sbc.b tcc__r3                           ; bytes left after the wrap
    beq +
    tay
    dey
    dey
    lda.b tcc__r1
    clc
    adc.b tcc__r3
    sta.b tcc__r1                           ; the source continues
    lda.w #bg_L1
    sta.b tcc__r2                           ; the ring starts again at 0
    jsr _hrun
+   rts

; Y = offset of the run's last entry (bytes); A 16-bit, X 16-bit
_hrun:
    lda [tcc__r1],y
    sta.b tcc__r0
    and.w #$03FF
    asl a
    tax
    lda.b tcc__r0
    and.w #$C000
    ora.w metatiles.topleft,x
    sta [tcc__r2],y
    dey
    dey
    bpl _hrun
    rts

;------------------------------------------------------------------------------
; _ProcessVerticalBuffer (internal): the new column, 29 entries
; A = tile index (bytes) of the topmost displayed tile, + 2; DB = $7E
;
; Entry j (0-28) is the map word at maptile_L1d + A - 2 + j * maprowsize,
; expanded through metatiles and written to bgvertleftbuf_L1[j]: the buffer
; holds the column top to bottom, in order, and mapVblank resolves the ring
; (the top entry belongs to tilemap row (mapcolidx / 2) & 31) by sending it in
; one or two transfers. The loop is unrolled: the destination is a constant of
; each copy, Y walks the source (data bank set once to the map's), X indexes
; metatiles, A stays 16-bit throughout. 288 mclk an entry against 940 for the
; loop of 2026-11-10 (examples/maps/map_scroll; devtools/libbench, row mapcol).
; Scratch: tcc__r0 the entry, tcc__r1 maprowsize.
;------------------------------------------------------------------------------
.MACRO VCOL_ENTRY ARGS SLOT                 ; Y = the entry's address in the map bank
    lda.w $0000,y
    sta.b tcc__r0
    and.w #$03FF
    asl a                                   ; carry clear: the index is under $800
    tax
    .IF SLOT < MAP_DISPH
    tya
    adc.b tcc__r1                           ; the next row (carry clear above)
    tay
    .ENDIF
    lda.b tcc__r0
    and.w #$C000
    ora.l metatiles.topleft,x
    sta.l bgvertleftbuf_L1 + SLOT * 2
.ENDM

_ProcessVerticalBuffer:
    clc
    adc maptile_L1d
    dec a
    dec a
    tay                                     ; Y = the top entry's address
    lda maprowsize
    sta.b tcc__r1

    ; the two transfers mapVblank makes: rows c0-31 from the buffer's start,
    ; then rows 0 on with the rest (none when c0 + 28 <= 31)
    lda mapcolidx
    and.w #$003E                            ; 2 * c0
    tax
    asl a
    asl a
    asl a
    asl a
    sta mapvtop                             ; c0 * 32: VRAM offset of the top row
    txa
    eor.w #$FFFF
    sec
    adc.w #64                               ; bytes from row c0 to row 31
    cmp.w #(MAP_DISPH + 1) * 2 + 1
    bcc +
    lda.w #(MAP_DISPH + 1) * 2
+   sta mapvlen1
    eor.w #$FFFF
    sec
    adc.w #(MAP_DISPH + 1) * 2
    sta mapvlen2

    phb
    sep #$20
    .ACCU 8
    lda maptile_L1b                         ; DB = the map's bank, once
    pha
    plb
    rep #$20
    .ACCU 16
    .REPEAT MAP_DISPH + 1 INDEX VSLOT
    VCOL_ENTRY VSLOT
    .ENDR
    plb
    rts

;------------------------------------------------------------------------------
; void mapVblank(void)
;------------------------------------------------------------------------------
mapVblank:
    php
    phb

    phx
    phy

    sep #$20
    .ACCU 8
    lda.b #$0
    pha
    plb

    lda.l mapupdbuf
    bne _mapvb1
    brl _mapvbend

_mapvb1:
    bpl _mapvb2

    lda #$81                                ; VMAIN_INCREMENT_HIGH | VMAIN_INCREMENT_32
    sta.l $2115

    ldx #$1801
    stx $4300

    ldx #bgvertleftbuf_L1.w
    stx $4302
    lda #:bgvertleftbuf_L1
    sta.l $4304

    ; the buffer holds the column top to bottom: rows c0 to 31 first,
    ; then, past the ring's wrap, rows 0 on (_ProcessVerticalBuffer)
    rep #$20
    .ACCU 16
    lda.l mapvtop
    clc
    adc bgvvramloc_L1
    sta $2116
    lda.l mapvlen1
    sta $4305
    sep #$20
    .ACCU 8
    lda #$1
    sta.l $420B

    rep #$20
    .ACCU 16
    lda.l mapvlen2
    beq _mapvb1b
    tay
    lda.l mapvlen1
    clc
    adc.w #bgvertleftbuf_L1
    sta $4302
    ldx bgvvramloc_L1
    stx $2116
    sty $4305
    sep #$20
    .ACCU 8
    lda #$1
    sta.l $420B

_mapvb1b:
    sep #$20
    .ACCU 8
    lda.l mapupdbuf

_mapvb2:
    cmp #MAP_UPD_WHOLE
    bne _mapvb3

    lda #$80
    sta.l $2115

    ldx #bg_L1.w
    stx $4302

    ldx #MAP_BG1_ADR
    stx $2116

    ldy #32 * 32 * 2                       ; Transfer all 32 rows (rows 30-31 are BSS-zeroed = tile 0)
    sty $4305

    lda #$1
    sta.l $420B

    brl _mapvbend

_mapvb3:
    lsr a
    bcs _mapvb4
    brl _mapvbend

_mapvb4:
    lda #$80
    sta.l $2115

    ldx #$1801
    stx $4300

    ldx #bg_L1.w
    stx $4302

    lda #:bg_L1
    sta.l $4304

    ldy #2 * 32
    lda #$1

    ldx bgleftvramlocl_L1
    stx $2116
    sty $4305
    sta.l $420B

    ldx bgrightvramlocr_L1
    stx $2116
    sty $4305
    sta.l $420B

_mapvbend:
    sep #$20
    .ACCU 8
    lda.l mapoptions
    and #MAP_OPT_BG2
    bne _mapvbbg2
    lda.l dispxofs_L1
    sta.l REG_BG1HOFS
    lda.l dispxofs_L1 + 1
    sta.l REG_BG1HOFS
    rep #$20
    .ACCU 16
    lda.l dispyofs_L1       ; already y - 1: the map keeps its offset one
                            ; short (PVSnesLib's `clc / sbc`, `dec a` above),
                            ; which is the VOFS convention. A second `dec a`
                            ; here (2026-09-12 to 2026-10-03) put the map one
                            ; line too low against the sprites.
    sep #$20
    .ACCU 8
    sta.l REG_BG1VOFS
    xba
    sta.l REG_BG1VOFS
    bra _mapvbend1

_mapvbbg2:
    lda.l dispxofs_L1
    sta.l REG_BG2HOFS
    lda.l dispxofs_L1 + 1
    sta.l REG_BG2HOFS
    rep #$20
    .ACCU 16
    lda.l dispyofs_L1       ; already y - 1 (see above)
    sep #$20
    .ACCU 8
    sta.l REG_BG2VOFS
    xba
    sta.l REG_BG2VOFS
    bra _mapvbend1

_mapvbend1:
    lda #$0
    sta.l mapupdbuf

    ply
    plx

    plb
    plp
    rtl

;------------------------------------------------------------------------------
; void mapUpdate(void)
;------------------------------------------------------------------------------
mapUpdate:
    php

    sep #$20
    .ACCU 8
    lda.l mapdirty
    beq _maupd1
    ; Runtime full refresh: push B, set bank $7E, then enter refresh
    phb
    lda #$7e
    pha
    plb
    jmp _mapRefreshAll1

_maupd1:
    phb

    lda #$7e
    pha
    plb

    rep #$30
    .ACCU 16
    .INDEX 16
    lda.l map_cam_x
    sec
    sbc.w mapvisibletopleftxpos
    bcc _mappud2
    cmp.w #MAP_MTSIZE
    bcc _maupd41
    cmp.w #MAP_MTSIZE * 2
    bcc _maupd4
    jmp _mapRefreshAll1

_maupd4:
    lda.l mapvisibletopleftxpos
    adc.w #MAP_MTSIZE
    sta.l mapvisibletopleftxpos

    lda.l mapvisibletopleftidx
    inc a
    inc a
    sta.l mapvisibletopleftidx

    clc
    adc.w #(MAP_DISPW + 1) * 2
    jsr _ProcessVerticalBuffer

    lda.l maprowidx
    clc
    adc #1 * 2
    sta.l maprowidx

    lda.l mapcolmetatileofs
    inc a
    and #$003F / 1
    sta.l mapcolmetatileofs

    eor #$0020 / 1
    bit #$0020 / 1
    beq _maupd42
    eor #$0420 / 1

_maupd42:
    clc
    adc #MAP_BG1_ADR
    sta.l bgvvramloc_L1

    sep #$20
    .ACCU 8
    lda #MAP_UPD_VERT
    tsb mapupdbuf

    rep    #$20
    .ACCU 16
_maupd41:
    bra _mapupd3

_mappud2:
    cmp.w #$FFF8
    bpl _mapupd5
    jmp _mapRefreshAll1

_mapupd5:
    lda.l mapvisibletopleftxpos
    sec
    sbc #MAP_MTSIZE
    sta.l mapvisibletopleftxpos

    lda.l mapvisibletopleftidx
    dec a
    dec a
    sta.l mapvisibletopleftidx
    inc a
    inc a
    jsr _ProcessVerticalBuffer

    lda.l maprowidx
    sec
    sbc #1 * 2
    sta.l maprowidx

    lda.l mapcolmetatileofs
    dec a
    and #$003F / 1
    sta.l mapcolmetatileofs

    bit #$0020 / 1
    beq _mapupd51
    EOR #$0420 / 1
_mapupd51:
    clc
    adc #MAP_BG1_ADR
    sta.l bgvvramloc_L1

    sep #$20
    .ACCU 8
    lda #MAP_UPD_VERT
    tsb mapupdbuf

    rep #$20
    .ACCU 16
_mapupd3:
    lda.l map_cam_x
    sec
    sbc mapdisplaydeltax
    sta.l dispxofs_L1

    lda.l map_cam_y
    sec
    sbc mapvisibletopleftypos
    bcc _mapupd6

    cmp #MAP_MTSIZE
    bcc _mapUpd81
    cmp #MAP_MTSIZE * 2
    bcc _mapupd8
    jmp _mapRefreshAll1
_mapupd8:
    lda.l mapvisibletopleftypos
    adc.w #MAP_MTSIZE
    sta.l mapvisibletopleftypos

    lda.l mapvisibletopleftidx
    clc
    adc.l maprowsize
    sta.l mapvisibletopleftidx
    clc
    adc.w mapadrrowlut+MAP_DISPH * 2
    jsr _ProcessHorizontalBuffer

    lda.l mapcolidx
    clc
    adc.w #1 * 2
    sta.l    mapcolidx

    lda.l maprowmetatileofs
    clc
    adc.w #32 * 1
    sta.l    maprowmetatileofs

    clc
    adc.w #28 * 32
    and #$03FF

    clc
    adc.w #MAP_BG1_ADR
    sta.l bgleftvramlocl_L1
    clc
    adc.w #32 * 32
    sta.l bgrightvramlocr_L1

    sep    #$20
    .ACCU 8
    lda #MAP_UPD_HORIZ
    tsb    mapupdbuf

    rep    #$30
    .ACCU 16
    .INDEX 16
_mapUpd81:
    bra _mapupd9
_mapupd6:
    cmp.w #$FFF8
    bpl _mapupda
    jmp _mapRefreshAll1

_mapupda:
    lda.l mapvisibletopleftypos
    sec
    sbc #MAP_MTSIZE
    sta.l mapvisibletopleftypos

    lda.l mapvisibletopleftidx
    sec
    sbc.l maprowsize
    sta.l mapvisibletopleftidx
    jsr _ProcessHorizontalBuffer

    lda.l mapcolidx
    sec
    sbc #1 * 2
    sta.l mapcolidx

    lda.l maprowmetatileofs
    sec
    sbc #32 * 1
    sta.l maprowmetatileofs

    and #$03FF
    clc
    adc #MAP_BG1_ADR
    sta.l bgleftvramlocl_L1
    clc
    adc #32 * 32
    sta.l bgrightvramlocr_L1

    sep #$20
    .ACCU 8
    lda #MAP_UPD_HORIZ
    tsb mapupdbuf
    rep #$20
    .ACCU 16

_mapupd9:
	lda.l map_cam_y
	clc
	sbc.l mapdisplaydeltay
	sta.l dispyofs_L1

    sep #$20
    .ACCU 8
    lda #MAP_UPD_POSIT
    tsb mapupdbuf

    plb
    plp
    rtl

.ENDS

;==============================================================================
; CODE SECTION 1 - mapGetMetaTile
;==============================================================================

.SECTION ".maps1_text" SUPERFREE

;------------------------------------------------------------------------------
; u16 mapGetMetaTile(u16 xpos, u16 ypos)
;------------------------------------------------------------------------------
mapGetMetaTile:
    php

    phx
    phy

    ; cproc L-to-R: ypos(p2) SP+9, xpos(p1) SP+11
    rep #$30
    .ACCU 16
    .INDEX 16
    lda  9,s                                ; ypos (param 2, closest)
    lsr
    lsr
    and #$FFFE
    tax

    lda 11,s                                ; xpos (param 1, farthest)
    lsr
    lsr
    and #$FFFE
    clc
    adc.l mapadrrowlut,x                    ; long: table at $7E:3000+, above the
    tax                                     ; WRAM mirror — absolute,X with the
                                            ; caller's DB reads open bus from C
                                            ; (DB=$00, issue #103)
    phx
    lda.l maptile_L1d                       ; long: same $7E RAMSECTION (#103)
    clc
    adc 1,s
    tax

    phb
    sep #$20
    .ACCU 8
    lda.l maptile_L1b                       ; DB = layer1map's bank (B1: was #$00,
    pha                                     ; hardcoded bank $00; now honours the
    plb                                     ; pointer's bank so the map can live
    rep #$20                                ; outside bank $00)
    .ACCU 16
    lda 0,x
    plb
    and #$03FF
    plx

    sta.b tcc__r0

    ply
    plx
    plp
    rtl

.ENDS

;==============================================================================
; CODE SECTION 2 - mapGetMetaTilesProp
;==============================================================================

.SECTION ".maps2_text" SUPERFREE

;------------------------------------------------------------------------------
; u16 mapGetMetaTilesProp(u16 xpos, u16 ypos)
;------------------------------------------------------------------------------
mapGetMetaTilesProp:
    php

    phx
    phy

    ; cproc L-to-R: ypos(p2) SP+9, xpos(p1) SP+11
    rep #$30
    .ACCU 16
    .INDEX 16
    lda  9,s                                ; ypos (param 2, closest)
    lsr
    lsr
    and #$FFFE
    tax

    lda 11,s                                ; xpos (param 1, farthest)
    lsr
    lsr
    and #$FFFE
    clc
    adc.l mapadrrowlut,x                    ; long: table at $7E:3000+, above the
    tax                                     ; WRAM mirror — absolute,X with the
                                            ; caller's DB reads open bus from C
                                            ; (DB=$00, issue #103)
    phx
    lda.l maptile_L1d                       ; long: same $7E RAMSECTION (#103)
    clc
    adc 1,s
    tax

    phb
    sep #$20
    .ACCU 8
    lda.l maptile_L1b                       ; DB = layer1map's bank (B1: was #$00,
    pha                                     ; hardcoded bank $00; now honours the
    plb                                     ; pointer's bank so the map can live
    rep #$20                                ; outside bank $00)
    .ACCU 16
    lda 0,x
    plb
    and #$03FF
    plx

    asl a
    tax
    lda.l metatilesprop,x                   ; long: $7E table, caller DB is $00
                                            ; from C — the issue #103 read

    sta.b tcc__r0

    ply
    plx
    plp
    rtl

.ENDS

;==============================================================================
; CODE SECTION 3 - mapSetMapOptions
;==============================================================================

.SECTION ".maps3_text" SUPERFREE

;------------------------------------------------------------------------------
; void mapSetMapOptions(u8 optmap)
;------------------------------------------------------------------------------
mapSetMapOptions:
    php
    phb

    sep #$20
    .ACCU 8
    lda.b #$7E
    pha
    plb

    lda 6,s                                 ; get options
    sta mapoptions

    plb
    plp
    rtl

.ENDS

;==============================================================================
; CODE SECTION 4 - Camera accessors
;==============================================================================

.SECTION ".maps4_text" SUPERFREE

;------------------------------------------------------------------------------
; u16 mapGetCameraX(void);
; u16 mapGetCameraY(void);
;------------------------------------------------------------------------------
; The camera position mapUpdateCamera() computed, in pixels. The variables
; were the exported globals x_pos / y_pos until 2026-10-03 (decision D4): a
; public header must not claim names a game will want for itself.
;------------------------------------------------------------------------------
mapGetCameraX:
    php
    rep #$20
    .ACCU 16
    lda.l map_cam_x
    plp
    rtl

mapGetCameraY:
    php
    rep #$20
    .ACCU 16
    lda.l map_cam_y
    plp
    rtl

.ENDS
