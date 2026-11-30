; Included ISOLATED in the namespace "nsp" (data.asm): every label it
; defines is nsp.<label>, and every label it names reaches the linker as
; nsp.<label> too. "ns_target" is not one of its own: the linker finds no
; nsp.ns_target and takes the global ns_target, because nsp is a namespace
; it knows (this file defines nsp.ns_words).

.SECTION "ns_words" SUPERFREE
ns_words:
    .dl ns_target           ; a plain reference: nsp.ns_target -> ns_target
    .db 0
    .dw ns_target + 1       ; a calculation: nsp.ns_target + 1
.ENDS
