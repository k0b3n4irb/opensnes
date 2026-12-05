OPENSNES := $(shell cd ../../../.. && pwd)

TARGET   := apu_send3.sfc
ROM_NAME := APU SEND3 PROBE
USE_LIB  := 1
LIB_MODULES := console apu

CSRC   := main.c
ASMSRC := data.asm guard.asm
SPCSRC := recv.spc700.asm

# make clean && make BENCH=1: the bench ROM (main.c), for luna profile
ifeq ($(BENCH),1)
CFLAGS += -DBENCH
endif

include $(OPENSNES)/make/common.mk
