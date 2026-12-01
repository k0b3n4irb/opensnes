; The dyn_budget fixture's frames: four 32x32 frames laid out as the dynamic
; engine reads one (lkup32oamS entry 0: four strips of 128 bytes, $200 apart).
; Every word of strip s of frame f is $8000 | f << 2 | s, so a strip read back
; from VRAM names the frame and the strip that reached it. $680 bytes a frame.

ASSET_SECTION "dbs_sheet"
dbs_sheet:
.rept 4 INDEX f
.rept 4 INDEX s
.rept 64
    .dw $8000 | (f << 2) | s
.endr
.if s < 3
    .dsb $180, 0
.endif
.endr
.endr
.ENDS
