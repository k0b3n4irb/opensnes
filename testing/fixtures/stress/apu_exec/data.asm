;----------------------------------------------------------------------
; apu_exec fixture: the APU image (clear.spc700.asm)
;----------------------------------------------------------------------

ASSET_SECTION ".rodata_clear"

spc_clear:      .incbin "clear.spc700.bin"
spc_clear_end:

.ends
