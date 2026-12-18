# Work done while the main thread waits for the NMI: vblankArm(),
# vblankPassed(), vblankWaitArmed() (snes/system.h) against the two forms they
# replace. Asserted by vblank_armed.toml (NTSC) and
# testing/manifests/stress_vblank_armed_pal.toml (PAL).
OPENSNES := $(shell cd ../../../.. && pwd)

TARGET   := vblank_armed.sfc
ROM_NAME := VBLANK ARMED PROBE
USE_LIB  := 1
LIB_MODULES := console

CSRC   := main.c

include $(OPENSNES)/make/common.mk
