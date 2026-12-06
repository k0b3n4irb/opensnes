OPENSNES := $(shell cd ../../../.. && pwd)

TARGET   := apu_exec.sfc
ROM_NAME := APU EXECUTE PROBE
USE_LIB  := 1
LIB_MODULES := console apu

CSRC   := main.c
ASMSRC := data.asm probe.asm
SPCSRC := clear.spc700.asm

include $(OPENSNES)/make/common.mk
