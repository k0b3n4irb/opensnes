;----------------------------------------------------------------------
; assets.inc — where bulk read-only data belongs
;
; Included automatically in every assembled file (make/common.mk,
; wrap_asm), so ASSET_SECTION is available with no .INCLUDE of your own.
;
; ## The problem it names
;
; `.SECTION "x" SUPERFREE` lets the linker choose a bank, and it chooses
; the first one that fits — bank $00. That is the same 32 KB your code
; lives in. A map, a tile sheet or a collision grid dropped in there
; costs you code space for nothing, and the cost is invisible: the build
; succeeds and the game runs, right up until one more const array pushes
; past the boundary. The RPG template sat at 12 free bytes in bank $00
; with 12 KB of map data parked there, for no reason at all.
;
; It is "for no reason" because that data never needed to be in bank $00:
;
;   - anything you hand to a lib DMA function (tiles, tilemaps,
;     palettes, fonts) travels as a FAR pointer — dmaCopyVram and
;     friends read the bank byte, so the source can live anywhere;
;   - anything you read from C through a `const` pointer compiles to a
;     bank-honouring far read since #121.
;
; Bank $00 is for code and for const data that C dereferences through a
; NON-const pointer. Everything else should be somewhere else.
;
; ## Use
;
;     ASSET_SECTION "townmap"
;     town_map:    .incbin "res/town_map.bin"
;     .ENDS
;
; The linker packs them itself, highest bank first, falling back down
; toward 1. Bank $00 is not in the list, which is the whole point.
;
; If you get it wrong, the post-link check tells you: every build prints
; how much asset data ended up in bank $00, and the existing ratchet
; hard-fails once free space runs out.
;
; ## When NOT to use it
;
; Data that C dereferences through a plain (non-const) pointer MUST stay
; in bank $00 — the compiler emits `lda.l $0000,x` for it and will read
; garbage from anywhere else. The build's bank-blind check catches that
; case, so if you are unsure: move it out, and let the build tell you.
;
; ## HiROM
;
; Verified on LoROM, SA-1 and HiROM (#127.3, 2026-09-07). HiROM units carry
; `.BASE $C0` (memmap_hirom.inc) so payload at offset $0000 of a high bank
; is addressed in the full 64 KB view ($Cn:0000); the wlalink fork keeps
; that base off RAMSECTION labels. Since #127.3 the compiler places its own
; const data (`.rodata.N`) with this very directive, so ASSET_SECTION is
; only needed for hand-written payload (.incbin, .db tables).
;----------------------------------------------------------------------

; SEMISUPERFREE with an explicit bank order: the linker tries 7 first and
; walks down, so payload packs away from the code bank and bank $00 is
; never a candidate. You do not pick a bank — an earlier version of this
; macro made you, which just moved the guesswork to the caller.
;
; The list is literal because it has to be: a `.DEFINE` is not expanded
; inside a BANKS clause (wlalink reports "malformed BANKS list"), and a
; bank outside the memory map is a hard link error ("out of range").
; 1-7 exist in every ROM memory map this SDK ships (LoROM, HiROM and
; SA-1 all declare 8 banks); if you write your own with fewer, narrow
; this list to match.
;
; The section name is prefixed with "asset." so the post-link report can
; identify declared payload exactly, instead of guessing from names (an
; earlier heuristic flagged `.text.bgSetMapPtr` because it contains "map").
.MACRO ASSET_SECTION ARGS name
.SECTION "asset.\1" SEMISUPERFREE BANKS ASSET_BANKS
.ENDM

; An asset nothing names is left out of the ROM (since 2026-11-30): the link
; runs `wlalink -d`, which drops every section no kept section refers to, and
; prints the dropped sections whose name starts with "asset." (the macros of
; this file and the asset tools' output):
;
;   [LD] assets nothing refers to, left out of the ROM: townmap (11520 bytes)
;
; A section you open by hand under another name (`.SECTION "x" SEMISUPERFREE`,
; SUPERFREE, FREE) and a C const object are dropped the same way, with no
; line. A label counts wherever it is used — C code, assembly, a `.dw`/`.dl`
; table, another asset, `_sizeof_label`, the bank byte `:label` — so what you
; load by name is always kept. What is not is a
; section whose bytes you reach only through a computed address: the bank
; after the one a label names, a `label + offset` that runs past the end of
; its section into the next, an address written as a number. Declare that
; one with ASSET_SECTION_KEEP: same placement, always linked (a hand-written
; section: KEEP at the end of its .SECTION line).
;
;     ASSET_SECTION_KEEP "song_part2"    ; read by the bank number of part 1 + 1
;     song_part2:  .incbin "res/song.bin" skip 32768
;     .ENDS
;
; (Two sections are never placed next to each other on purpose: if your code
; walks from one into the next, give it one section per bank and a label in
; each, which is what the asset tools write.) LD_DISCARD=0 in the Makefile
; links every section, as before 2026-10-08.
.MACRO ASSET_SECTION_KEEP ARGS name
.SECTION "asset.\1" SEMISUPERFREE BANKS ASSET_BANKS KEEP
.ENDM

; Code run from WRAM (since 2026-09-29, RAM_CODE_SIZE > 0 in the Makefile):
;
;   RAM_CODE_SECTION "my_loop"
;   my_loop:  ...          ; labels resolve to $7E:xxxx
;       rtl
;   .ENDS
;
; Stored in ROM, copied to WRAM by crt0 at boot (templates/ram_code_start.asm).
; Call it with jsl; it may not call or read ROM while the ROM is not the
; CPU's. BASE $7D: the window is stored in ROM bank 1, and 1 + $7D = $7E.
.MACRO RAM_CODE_SECTION ARGS name
.IFNDEF RAM_CODE
.FAIL "RAM_CODE_SECTION used but the project has no RAM code window: set RAM_CODE_SIZE in the Makefile"
.ENDIF
.SECTION "ram_code.\1" BASE $7D APPENDTO ".ram_code"
.ENDM

; The Super FX program (since 2026-10-03):
;
;   GSU_SECTION "program"
;   gsu_program:      .incbin "game.sfx.bin"
;   gsu_program_end:
;   .ENDS
;
; Without GSU_BANK in the Makefile it is an ASSET_SECTION: the linker places
; the binary where it fits and the program must be position-independent.
; With GSU_BANK = n it is forced to the start of ROM bank n ($n:8000), the
; address the .sfx was assembled for (templates/memmap_gsu.inc), so the
; program's absolute jumps and its tables in ROM are right. One program per
; ROM in that case; the link fails if something else is forced there.
.MACRO GSU_SECTION ARGS name
.IFDEF GSU_BANK_VAL
.SECTION "gsu.\1" BANK GSU_BANK_VAL SLOT "ROM" ORGA $8000 FORCE
.ELSE
.SECTION "asset.\1" SEMISUPERFREE BANKS ASSET_BANKS
.ENDIF
.ENDM
