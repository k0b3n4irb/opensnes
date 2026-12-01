;==============================================================================
; libtest_wram_dma: the characters in ROM, and the bank-$7F buffers
;
; A character byte is pat(salt, k, i) = (k * 13 + i * 3 + salt * $5B) & $FF,
; k the character's index in its part, i the byte (main.c computes the same).
; tr_rom0: part 0 of every run, salt 0. tr_rom1: part 1 of the ROM control,
; salt 1. 32 characters each.
;==============================================================================

ASSET_SECTION "wramdma_rom"

tr_rom0:
.REPEAT 1024 INDEX I
.db ((I >> 5) * 13 + (I & 31) * 3) & $FF
.ENDR

tr_rom1:
.REPEAT 1024 INDEX I
.db ((I >> 5) * 13 + (I & 31) * 3 + $5B) & $FF
.ENDR

.ENDS

; The bank-$7F sources: characters of part 1, and an object table.
.RAMSECTION "wramdma_7f" BANK $7F SLOT 3
    tr_chars_7f dsb 1024
    ob_table_7f dsw 16
.ENDS
