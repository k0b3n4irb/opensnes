;----------------------------------------------------------------------
; apu_exec fixture: a program whose first act is to write its port 0.
;
; The IPL echoes apuExecute()'s command on port 0, then jumps here; the
; first instruction clears the port 22 SPC700 cycles after the echo (some
; 460 master cycles). Then it polls for apuReset()'s request
; (APU_CHECK_RESET, templates/memmap_spc700.inc) and goes back to the IPL.
;----------------------------------------------------------------------

.include "memmap_spc700.inc"

.BANK 0 SLOT 0
.ORG $0200

start:
    mov $F4, #$00           ; port 0 = 0: the IPL's echo is gone
loop:
    APU_CHECK_RESET
    bra loop
