# The apu_order fixture with the apustream module's buffers in WRAM bank $7F
# (APUSTREAM_BANK := 7F, make/common.mk) beside a project buffer of its own
# in the same bank (user7f.asm). Asserted by apu_order7f.toml.
OPENSNES := $(shell cd ../../../.. && pwd)

TARGET   := apu_order7f.sfc
ROM_NAME := APU ORDER 7F PROBE
USE_LIB  := 1
LIB_MODULES := console apustream
APUSTREAM_BANK := 7F

CSRC   := main.c
ASMSRC := user7f.asm
CFLAGS += -DUSER7F

include $(OPENSNES)/make/common.mk
