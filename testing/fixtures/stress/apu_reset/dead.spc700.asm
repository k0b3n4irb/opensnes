;----------------------------------------------------------------------
; apu_reset fixture — a program that never polls: what apuReset() meets
; when the APU program was not built with APU_CHECK_RESET, or crashed.
;----------------------------------------------------------------------

.include "memmap_spc700.inc"

.BANK 0 SLOT 0
.ORG $0200

start:
    bra start
