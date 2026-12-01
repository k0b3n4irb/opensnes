# Library copies into WRAM from a source the caller gives, when that source
# is itself in WRAM (2026-12-01): the console cannot DMA from WRAM to the
# WRAM data port ($2180). objLoadObjects() with its table in plain C RAM,
# FAR RAM and bank $7F; the tilering staging copy with characters in the
# same three places, mixed with characters in ROM within one frame.
# Asserted by testing/manifests/libtest_wram_dma.toml.
OPENSNES := $(shell cd ../../.. && pwd)
TARGET      := libtest_wram_dma.sfc
ROM_NAME    := LIB TEST WRAM DMA
CSRC        := main.c
ASMSRC      := data.asm
USE_LIB     := 1
LIB_MODULES := console dma tilering vramqueue object
include $(OPENSNES)/make/common.mk
