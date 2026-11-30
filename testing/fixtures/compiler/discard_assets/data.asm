; Three assets in the asset banks (SEMISUPERFREE, templates/assets.inc):
; one main.c reads by name, one nothing names, one declared KEEP that
; nothing names either. `wlalink -d` must drop the second and keep the
; other two (test_discard_assets.py).

ASSET_SECTION "used_blob"
used_blob:
    .db $5A, $A5, $11, $22
used_blob_end:
.ENDS

ASSET_SECTION "unused_blob"
unused_blob:
    .dsb 4096, $EE
unused_blob_end:
.ENDS

ASSET_SECTION_KEEP "kept_blob"
kept_blob:
    .db $C3, $3C, $77, $88
kept_blob_end:
.ENDS

; Named only through _sizeof_sized_blob (in blob_sizes, which main.c reads):
; that reference must keep the section, or the link fails on an unknown label.
ASSET_SECTION "sized_blob"
sized_blob:
    .db 1, 2, 3, 4, 5, 6
sized_blob_end:
.ENDS

; Named only through its bank byte, :bank_blob (in blob_sizes).
ASSET_SECTION "bank_blob"
bank_blob:
    .db $B0, $0B
bank_blob_end:
.ENDS

ASSET_SECTION "blob_sizes"
blob_sizes:
    .dw _sizeof_sized_blob
    .db :bank_blob, 0
blob_sizes_end:
.ENDS
