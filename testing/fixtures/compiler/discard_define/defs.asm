; Definitions written inside a section that nothing names (test_discard_define.py).
;
; The three .DEFINEs below sit in an asset section (SEMISUPERFREE, discardable
; by -d) that no label of the program names: `wlalink -d` drops it. They name
; def_target, in another asset section that only they name. A .DEFINE is not
; part of its section's bytes: data.asm (another object) uses all three, so -d
; must keep def_target's section, as it does for a .DEFINE at file scope.
; Before the wla-dx fix of 2026-11-30, -d dropped both sections and wrote
; $0000, $0001 and the bank $00 for the three, without a word.

ASSET_SECTION "def_holder"
.DEFINE DEF_ALIAS def_target EXPORT
.DEFINE DEF_PLUS1 def_target + 1 EXPORT
.DEFINE DEF_BANK :def_target EXPORT
    .db 0
.ENDS

ASSET_SECTION "def_target"
def_target:
    .db $5A, $A5
.ENDS
