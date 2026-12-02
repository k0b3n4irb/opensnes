;----------------------------------------------------------------------
; apu_reset fixture — the two APU images (tone.spc700.asm, dead.spc700.asm)
;----------------------------------------------------------------------

ASSET_SECTION ".rodata_tone"

spc_tone:       .incbin "tone.spc700.bin"
spc_tone_end:

.ends

ASSET_SECTION ".rodata_dead"

spc_dead:       .incbin "dead.spc700.bin"
spc_dead_end:

.ends
