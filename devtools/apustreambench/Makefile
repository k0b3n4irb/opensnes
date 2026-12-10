# One build of the bench; run.py copies this folder per run and passes
# OPENSNES, writes scenario.h, stream.asm and the two data blobs. With
# MODSRC set, the apustream module is assembled from that source with the
# project (the variants: -D options in MODFLAGS) instead of the library's.
TARGET   := apustreambench.sfc
ROM_NAME := APUSTREAM BENCH
USE_LIB  := 1
CSRC     := main.c
ASMSRC   := stream.asm
ifeq ($(MODSRC),)
LIB_MODULES := console apustream
else
LIB_MODULES := console apu hdma
ASMSRC += apustream_mod.asm
CSRC   += apustream_mod_c.c
endif
include $(OPENSNES)/make/common.mk
