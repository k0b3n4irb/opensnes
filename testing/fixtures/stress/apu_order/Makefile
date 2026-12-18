# Orders to the driver while the apustream module streams (apuStreamOrder(),
# snes/apustream.h). Asserted by apu_order.toml (NTSC) and
# testing/manifests/stress_apu_order_pal.toml (PAL).
OPENSNES := $(shell cd ../../../.. && pwd)

TARGET   := apu_order.sfc
ROM_NAME := APU ORDER PROBE
USE_LIB  := 1
LIB_MODULES := console apustream

CSRC   := main.c

include $(OPENSNES)/make/common.mk
