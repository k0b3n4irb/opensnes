OPENSNES := $(shell cd ../../../.. && pwd)

TARGET   := apu_reset.sfc
ROM_NAME := APU RESET PROBE
USE_LIB  := 1
LIB_MODULES := console apu

CSRC   := main.c
ASMSRC := data.asm
SPCSRC := tone.spc700.asm dead.spc700.asm

include $(OPENSNES)/make/common.mk
