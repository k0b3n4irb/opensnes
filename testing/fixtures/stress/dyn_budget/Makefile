OPENSNES := $(shell cd ../../../.. && pwd)

TARGET   := dyn_budget.sfc
ROM_NAME := DYN BUDGET PROBE
USE_LIB  := 1
LIB_MODULES := console sprite sprite_dynamic sprite_lut dma vramqueue

CSRC   := main.c
ASMSRC := data.asm    # four tagged 32x32 frames

include $(OPENSNES)/make/common.mk
