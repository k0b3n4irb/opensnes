; A namespaced include whose labels name a global label (test_link_namespace.py).
;
; ns_target is in an asset section (SEMISUPERFREE, discardable by -d) that
; nothing names but ns_part.asm, through nsp.ns_target. The link resolves
; that name to ns_target (nsp is a namespace of this link) and -d keeps the
; section: before the wla-dx fix of 2026-11-30, -d dropped it and wrote
; $0000 for the reference without a word.

ASSET_SECTION "ns_target"
ns_target:
    .db $5A, $A5
ns_target_end:
.ENDS

.INCLUDE "ns_part.asm" NAMESPACE "nsp" ISOLATED

; The one global name main.c reads: the address of nsp.ns_words (found as
; it is, no fallback), on four bytes.
.SECTION "ns_ptr" SUPERFREE
ns_ptr:
    .dl nsp.ns_words
    .db 0
.ENDS
