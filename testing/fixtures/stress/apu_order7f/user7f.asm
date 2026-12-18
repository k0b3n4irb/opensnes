; A project buffer in WRAM bank $7F, declared the way docs/tutorials/far_ram.md
; teaches (SLOT 3, the whole bank): the linker must keep it apart from the
; apustream module's buffers, which APUSTREAM_BANK := 7F puts in the same
; bank and slot. main.c fills it before the stream and checks it after.

.RAMSECTION ".user7f" BANK $7F SLOT 3
user7f:     dsb 4096
.ENDS
