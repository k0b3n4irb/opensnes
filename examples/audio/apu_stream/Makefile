# apu_stream — 16 KB sent to APU RAM by HDMA during the picture (apustream)

OPENSNES := $(shell cd ../../.. && pwd)

TARGET   := apu_stream.sfc
ROM_NAME := APU STREAM

USE_LIB     := 1
LIB_MODULES := console dma text background sprite apustream

CSRC   := main.c

include $(OPENSNES)/make/common.mk
