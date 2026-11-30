; The live user of the definitions of defs.asm (test_discard_define.py).
;
; def_words holds DEF_ALIAS (a plain alias of def_target), DEF_BANK (its bank
; byte) and the low word of DEF_PLUS1 (a calculation). The three come from
; another object, whose section -d discards; nothing here names def_target
; itself.

.SECTION "def_words" SUPERFREE
def_words:
    .dw DEF_ALIAS
    .db DEF_BANK
    .db 0
    .dw DEF_PLUS1
.ENDS

; The one global name main.c reads: the address of def_words, on four bytes.
.SECTION "def_ptr" SUPERFREE
def_ptr:
    .dl def_words
    .db 0
.ENDS
