#==============================================================================
# OpenSNES Library - Makefile
#==============================================================================
#
# Builds the OpenSNES library for LoROM, HiROM, and SA-1 modes.
# Output:
#   build/lorom/*.o  - Object files for LoROM projects
#   build/hirom/*.o  - Object files for HiROM projects
#   build/sa1/*.o    - Object files for SA-1 projects
#
# Usage:
#   make            # Build library (all modes)
#   make lorom      # Build LoROM library only
#   make hirom      # Build HiROM library only
#   make sa1        # Build SA-1 library only
#   make clean      # Clean all build artifacts
#
#==============================================================================

.PHONY: all lorom hirom sa1 superfx clean

# Directories
SRCDIR = source
CONTRIBDIR = contrib
INCDIR = include
BUILDDIR_LOROM = build/lorom
BUILDDIR_HIROM = build/hirom
BUILDDIR_SA1   = build/sa1
BUILDDIR_SUPERFX = build/superfx

# Memory-map templates included by every C-derived .asm (see wrap step below).
# Listed as deps on every C compile rule so a memmap edit triggers a rebuild
# instead of producing stale objects that link silently against the new map.
MEMMAP_LOROM   = ../templates/memmap.inc
MEMMAP_HIROM   = ../templates/memmap_hirom.inc
MEMMAP_SA1     = ../templates/memmap_sa1.inc
MEMMAP_SUPERFX = ../templates/memmap.inc

# Tools (using QBE-based compiler)
CC = ../bin/cc65816
# The library's C objects are rebuilt when the compiler changes: a `make`
# after a compiler update otherwise linked games against library functions
# the OLD compiler had made. By a stamp holding a checksum of the three
# binaries, written below only when it changes — not by naming the binaries
# as prerequisites of the pattern rules, which on Windows left every C
# object unbuilt without an error (see COMPILER_ID in make/common.mk,
# 2026-10-10).
COMPILER_ID := $(shell cksum $(wildcard ../bin/cc65816* ../bin/cproc-qbe* ../bin/qbe*) </dev/null 2>/dev/null | cksum | tr -d ' \t')
COMPILER_STAMP := build/.compiler_id
AS = ../bin/wla-65816
SPC_AS = ../bin/wla-spc700
LD = ../bin/wlalink

# Flags
CFLAGS = -I$(INCDIR)

# clang syntax pre-pass — the same warnings gate every example gets from
# make/common.mk (cproc has no -W flags of its own). Runs once per source
# object; SKIP_LINT=1 bypasses (environments without clang). Keep the flag
# list in sync with CLANG_LINT_FLAGS in make/common.mk.
CLANG_LINT_FLAGS = -fsyntax-only -Wall -Wextra -Werror \
	-Wno-pointer-to-int-cast -Wno-int-to-pointer-cast \
	-Wno-unused-parameter
ifneq ($(SKIP_LINT),1)
define LINT_C
	@if command -v clang >/dev/null 2>&1; then \
		clang $(CLANG_LINT_FLAGS) -I$(INCDIR) $< || \
			(echo "  lint failed for $< — fix the warning or use SKIP_LINT=1 to bypass"; exit 1); \
	fi
endef
else
LINT_C =
endif
ASFLAGS = -I $(SRCDIR) -I $(INCDIR)/asm -I ../templates -o

# Source files
# Note: crt0.asm is startup code that requires hdr.asm - each ROM provides its own
# Note: sm_spc.asm is included by snesmod.asm, so we exclude it from direct compilation
# Note: contrib/ holds non-core engine modules (object.asm = 3124 LOC game-entity
#       engine, treated as a contrib because it sits outside the hardware-library
#       scope). They build with the same pipeline, but lib/contrib/README.md flags
#       them as non-essential — examples that don't need them won't link them.
C_SOURCES = $(wildcard $(SRCDIR)/*.c)
# Exclude crt0 (per-ROM), sm_spc (included by snesmod), superfx (SuperFX-only),
# audio_driver.spc700 and sm_spc.spc700 (SPC700 sources — built by wla-spc700
# into the blobs audio_blob.asm and sm_spc.asm incbin, NOT 65816 sources)
ASM_SOURCES = $(filter-out $(SRCDIR)/crt0.asm $(SRCDIR)/sm_spc.asm $(SRCDIR)/superfx.asm $(SRCDIR)/audio_driver.spc700.asm $(SRCDIR)/sm_spc.spc700.asm $(SRCDIR)/apustream_recv.spc700.asm, $(wildcard $(SRCDIR)/*.asm)) \
              $(wildcard $(CONTRIBDIR)/*.asm)
ASM_SOURCES_SUPERFX_ONLY = $(SRCDIR)/superfx.asm

# Helper: convert each ASM source path (in either source/ or contrib/) to the
# matching $(BUILDDIR)/<basename>-asm.o object path. The double `notdir+patsubst`
# strips the source-tree prefix so contrib/object.asm and source/foo.asm produce
# build/<mode>/object-asm.o and build/<mode>/foo-asm.o respectively.
asm_objects = $(addprefix $(1)/,$(addsuffix -asm.o,$(basename $(notdir $(ASM_SOURCES)))))
asm_objects_superfx_only = $(addprefix $(1)/,$(addsuffix -asm.o,$(basename $(notdir $(ASM_SOURCES_SUPERFX_ONLY)))))

# Object files - LoROM
C_OBJECTS_LOROM = $(C_SOURCES:$(SRCDIR)/%.c=$(BUILDDIR_LOROM)/%.o)
ASM_OBJECTS_LOROM = $(call asm_objects,$(BUILDDIR_LOROM))
OBJECTS_LOROM = $(C_OBJECTS_LOROM) $(ASM_OBJECTS_LOROM) $(BUILDDIR_LOROM)/bank7f/apustream-asm.o

# Object files - HiROM
C_OBJECTS_HIROM = $(C_SOURCES:$(SRCDIR)/%.c=$(BUILDDIR_HIROM)/%.o)
ASM_OBJECTS_HIROM = $(call asm_objects,$(BUILDDIR_HIROM))
OBJECTS_HIROM = $(C_OBJECTS_HIROM) $(ASM_OBJECTS_HIROM) $(BUILDDIR_HIROM)/bank7f/apustream-asm.o

# Object files - SA-1 (same bank layout as LoROM, different header)
C_OBJECTS_SA1 = $(C_SOURCES:$(SRCDIR)/%.c=$(BUILDDIR_SA1)/%.o)
ASM_OBJECTS_SA1 = $(call asm_objects,$(BUILDDIR_SA1))
OBJECTS_SA1 = $(C_OBJECTS_SA1) $(ASM_OBJECTS_SA1) $(BUILDDIR_SA1)/bank7f/apustream-asm.o

# Object files - SuperFX (LoROM-based + SuperFX-only ASM modules)
C_OBJECTS_SUPERFX = $(C_SOURCES:$(SRCDIR)/%.c=$(BUILDDIR_SUPERFX)/%.o)
ASM_OBJECTS_SUPERFX = $(call asm_objects,$(BUILDDIR_SUPERFX)) $(call asm_objects_superfx_only,$(BUILDDIR_SUPERFX))
OBJECTS_SUPERFX = $(C_OBJECTS_SUPERFX) $(ASM_OBJECTS_SUPERFX) $(BUILDDIR_SUPERFX)/bank7f/apustream-asm.o

# Dependencies the pattern rules below do not name (build audit 2026-09-26).
# An asm object also depends on what its source .INCLUDEs — sm_spc.asm (the
# SNESMOD SPC700 driver, included by snesmod.asm), blockcopy.inc, the memory
# maps — and a C object on the public headers. Without these, editing the
# driver or a header left the old object in place and every ROM linked it:
# found 2026-09-26 when a driver fix did not reach the ROM. Blanket rather
# than exact: the whole lib rebuilds in seconds, a stale object is silent.
# These rules come before `all:` in the file: pin the default goal.
.DEFAULT_GOAL := all
LIB_ASM_DEPS := $(wildcard $(SRCDIR)/*.inc $(CONTRIBDIR)/*.inc ../templates/*.inc) $(SRCDIR)/sm_spc.asm
LIB_C_DEPS   := $(wildcard $(INCDIR)/snes.h $(INCDIR)/snes/*.h)
$(ASM_OBJECTS_LOROM) $(ASM_OBJECTS_HIROM) $(ASM_OBJECTS_SA1) $(ASM_OBJECTS_SUPERFX): $(LIB_ASM_DEPS)
$(C_OBJECTS_LOROM) $(C_OBJECTS_HIROM) $(C_OBJECTS_SA1) $(C_OBJECTS_SUPERFX): $(LIB_C_DEPS) $(COMPILER_STAMP)

# Rewritten only when the checksum differs, so that its date moves with the
# compiler and not with each `make`.
$(COMPILER_STAMP): FORCE_COMPILER_ID
	@mkdir -p build
	@if [ "$$(cat $@ 2>/dev/null)" != "$(COMPILER_ID)" ]; then echo "$(COMPILER_ID)" > $@; fi
.PHONY: FORCE_COMPILER_ID
FORCE_COMPILER_ID:

#------------------------------------------------------------------------------
# The label index: which module defines each global label of a flavour
# (2026-10-27). A project's link that fails on an unknown label reads it to
# name the module missing from its LIB_MODULES (make/common.mk, link_hint),
# where wlalink can only say "unknown label". One line per label:
# `label module`. C modules give the labels of their compiled .c.asm, the
# assembly modules those of their source; local (@), anonymous and
# dotted labels (C statics) are left out.
#------------------------------------------------------------------------------
define LABEL_INDEX
	@for f in $(1)/*.c.asm; do \
		[ -f "$$f" ] || continue; m=$$(basename "$$f" .c.asm); \
		sed -n "s/^\([A-Za-z][A-Za-z0-9_]*\):.*/\1 $$m/p" "$$f"; \
	done > $(1)/symbols.txt.tmp
	@for o in $(1)/*-asm.o; do \
		[ -f "$$o" ] || continue; m=$$(basename "$$o" -asm.o); \
		for s in $(SRCDIR)/$$m.asm $(CONTRIBDIR)/$$m.asm; do \
			if [ -f "$$s" ]; then sed -n "s/^\([A-Za-z][A-Za-z0-9_]*\):.*/\1 $$m/p" "$$s"; fi; \
		done; \
	done >> $(1)/symbols.txt.tmp
	@sort -u $(1)/symbols.txt.tmp > $(1)/symbols.txt && rm -f $(1)/symbols.txt.tmp
endef

#------------------------------------------------------------------------------
# Main Target - Build All
#------------------------------------------------------------------------------

all: lorom hirom sa1 superfx
	@echo "========================================"
	@echo "  Library built:"
	@echo "    LoROM:    $(BUILDDIR_LOROM)/"
	@echo "    HiROM:    $(BUILDDIR_HIROM)/"
	@echo "    SA-1:     $(BUILDDIR_SA1)/"
	@echo "    SuperFX:  $(BUILDDIR_SUPERFX)/"
	@echo "========================================"

#------------------------------------------------------------------------------
# Audio v2 SPC700 driver — built from source into the blob audio_blob.asm
# incbins. Same binary for all 4 variants (ARAM is mapper-agnostic).
# 2 KB budget enforced here: the ARAM map reserves $0200-$09FF for driver
# code.
# NOTE: this block sits AFTER `all:` on purpose — the first rule in a
# Makefile is the default goal.
#------------------------------------------------------------------------------

DRIVER_BIN = $(SRCDIR)/audio_driver.spc700.bin
DRIVER_BUDGET = 2048

# Test knob, not a setting: the turns cmd_koff holds the KOFF mask
# (KOFF_HOLD_TURNS in the driver, 21 when empty). The stress fixture
# testing/fixtures/stress/koff_hold is built against a library made with a
# hold too short (AUDIO_KOFF_HOLD_TURNS=8) to show that it counts the voices
# a short hold leaves playing. The stamp rebuilds the driver when it changes.
AUDIO_KOFF_HOLD_TURNS ?=
KOFF_STAMP := build/.audio_koff_hold
$(KOFF_STAMP): FORCE_COMPILER_ID
	@mkdir -p build
	@if [ "$$(cat $@ 2>/dev/null)" != "turns=$(AUDIO_KOFF_HOLD_TURNS)" ]; then echo "turns=$(AUDIO_KOFF_HOLD_TURNS)" > $@; fi

$(DRIVER_BIN): $(SRCDIR)/audio_driver.spc700.asm ../templates/memmap_spc700.inc $(KOFF_STAMP)
	@echo "[SPC] $< -> $@"
	@$(SPC_AS) -I ../templates $(if $(AUDIO_KOFF_HOLD_TURNS),-D KOFF_HOLD_TURNS=$(AUDIO_KOFF_HOLD_TURNS)) -o $(SRCDIR)/audio_driver.spc700.o $<
	@echo "[objects]" > $(SRCDIR)/audio_driver.link
	@echo "$(SRCDIR)/audio_driver.spc700.o" >> $(SRCDIR)/audio_driver.link
	@$(LD) -b $(SRCDIR)/audio_driver.link $@
	@rm -f $(SRCDIR)/audio_driver.spc700.o $(SRCDIR)/audio_driver.link
	@size=$$(wc -c < $@ | tr -d ' '); \
	if [ $$size -gt $(DRIVER_BUDGET) ]; then \
		echo "FAIL: audio driver is $$size bytes > $(DRIVER_BUDGET)-byte ARAM budget"; \
		rm -f $@; exit 1; \
	fi

# The SNESMOD driver, built from its source the same way (sm_spc.asm incbins
# it, snesmod.asm includes sm_spc.asm). opensnes-music builds it too, through
# this rule, for the .spc it writes. 5522 bytes: they load at $0400 and the
# module at $1A00, so it may not pass $1600.
SM_SPC_BIN = $(SRCDIR)/sm_spc.spc700.bin
SM_SPC_BUDGET = 5632

# Two makes may build it at once (`make tools lib`, `make -j`: the tool's
# rule and the library's), so each assembles into files of its own, named
# by its shell's PID, and moves the result in place: shared temporaries
# made 17 of 20 concurrent builds fail.
$(SM_SPC_BIN): $(SRCDIR)/sm_spc.spc700.asm
	@echo "[SPC] $< -> $@"
	@tmp=$(SRCDIR)/sm_spc.tmp$$$$; \
	$(SPC_AS) -o $$tmp.o $< && \
	printf '[objects]\n%s\n' $$tmp.o > $$tmp.link && \
	$(LD) -b $$tmp.link $$tmp.bin; st=$$?; \
	rm -f $$tmp.o $$tmp.link; \
	if [ $$st -ne 0 ]; then rm -f $$tmp.bin; exit $$st; fi; \
	size=$$(wc -c < $$tmp.bin | tr -d ' '); \
	if [ $$size -gt $(SM_SPC_BUDGET) ]; then \
		echo "FAIL: SNESMOD driver is $$size bytes > $(SM_SPC_BUDGET)"' ($$0400 to the module at $$1A00)'; \
		rm -f $$tmp.bin; exit 1; \
	fi; \
	mv -f $$tmp.bin $@

$(BUILDDIR_LOROM)/snesmod-asm.o: $(SM_SPC_BIN)
$(BUILDDIR_HIROM)/snesmod-asm.o: $(SM_SPC_BIN)
$(BUILDDIR_SA1)/snesmod-asm.o: $(SM_SPC_BIN)
$(BUILDDIR_SUPERFX)/snesmod-asm.o: $(SM_SPC_BIN)

# The blob wrapper must re-assemble whenever the driver binary changes
# (dependency merged into the pattern rules of each variant).
# The apustream receiver (apustream.asm incbins it), built the same way.
# Its resident code is at $0200-$02FF, which snes/apustream.h tells a user to
# keep free of destinations: the assembler refuses a resident section over
# 256 bytes (SIZE 256). Its start-up code, run once, follows at $0300, where
# destinations may begin; the image may not pass $03FF.
APUSTREAM_RECV_BIN = $(SRCDIR)/apustream_recv.spc700.bin
APUSTREAM_RECV_BUDGET = 512
$(APUSTREAM_RECV_BIN): $(SRCDIR)/apustream_recv.spc700.asm ../templates/memmap_spc700.inc
	@echo "[SPC] $< -> $@"
	@tmp=$(SRCDIR)/apustream_recv.tmp$$$$; \
	$(SPC_AS) -I ../templates -o $$tmp.o $< && \
	printf '[objects]\n%s\n' $$tmp.o > $$tmp.link && \
	$(LD) -b $$tmp.link $$tmp.bin; st=$$?; \
	rm -f $$tmp.o $$tmp.link; \
	if [ $$st -ne 0 ]; then rm -f $$tmp.bin; exit $$st; fi; \
	size=$$(wc -c < $$tmp.bin | tr -d ' '); \
	if [ $$size -gt $(APUSTREAM_RECV_BUDGET) ]; then \
		echo "FAIL: apustream receiver is $$size bytes > $(APUSTREAM_RECV_BUDGET)"' ($$0200-$$03FF)'; \
		rm -f $$tmp.bin; exit 1; \
	fi; \
	mv -f $$tmp.bin $@
$(BUILDDIR_LOROM)/apustream-asm.o: $(APUSTREAM_RECV_BIN)
$(BUILDDIR_HIROM)/apustream-asm.o: $(APUSTREAM_RECV_BIN)
$(BUILDDIR_SA1)/apustream-asm.o: $(APUSTREAM_RECV_BIN)
$(BUILDDIR_SUPERFX)/apustream-asm.o: $(APUSTREAM_RECV_BIN)

# The apustream module assembled a second time with its buffers in WRAM bank
# $7F (APUSTREAM_BANK = 127): a project picks it with APUSTREAM_BANK := 7F
# (make/common.mk links it instead of <flavour>/apustream-asm.o). In a
# subfolder, so that it is no module of its own (LIB_MODULES, the label index
# and link_modules.py read <flavour>/*.o). Its text beside it, like every
# object (opensnes-rom place / check read the call graph from it).
define APUSTREAM_7F_RULE
$(1)/bank7f/apustream-asm.o: $(SRCDIR)/apustream.asm $(APUSTREAM_RECV_BIN) $(LIB_ASM_DEPS)
	@mkdir -p $(1)/bank7f
	@echo "[AS-$(2)] $$< (buffers in bank 7F)"
	@$$(AS) $(3) -D APUSTREAM_BANK=127 $$(ASFLAGS) $$@ $$<
	@cp $$< $$(@:.o=.text.asm)
endef
$(eval $(call APUSTREAM_7F_RULE,$(BUILDDIR_LOROM),LOROM,))
$(eval $(call APUSTREAM_7F_RULE,$(BUILDDIR_HIROM),HIROM,-D HIROM))
$(eval $(call APUSTREAM_7F_RULE,$(BUILDDIR_SA1),SA1,-D SA1))
$(eval $(call APUSTREAM_7F_RULE,$(BUILDDIR_SUPERFX),SUPERFX,-D SUPERFX))

$(BUILDDIR_LOROM)/audio_blob-asm.o: $(DRIVER_BIN)
$(BUILDDIR_HIROM)/audio_blob-asm.o: $(DRIVER_BIN)
$(BUILDDIR_SA1)/audio_blob-asm.o: $(DRIVER_BIN)
$(BUILDDIR_SUPERFX)/audio_blob-asm.o: $(DRIVER_BIN)

#------------------------------------------------------------------------------
# LoROM Build
#------------------------------------------------------------------------------

lorom: $(OBJECTS_LOROM) $(BUILDDIR_LOROM)/symbols.txt
	@echo "[DONE] LoROM library: $(BUILDDIR_LOROM)/"

$(BUILDDIR_LOROM)/symbols.txt: $(OBJECTS_LOROM)
	$(call LABEL_INDEX,$(BUILDDIR_LOROM))


# C compilation for LoROM
$(BUILDDIR_LOROM)/%.o: $(SRCDIR)/%.c $(MEMMAP_LOROM) | $(BUILDDIR_LOROM)
	@echo "[CC-LOROM] $<"
	$(LINT_C)
	@$(CC) $(CFLAGS) $< -o $(BUILDDIR_LOROM)/$*.c.asm
	@echo '.include "memmap.inc"' > $(BUILDDIR_LOROM)/$*.asm
	@echo '' >> $(BUILDDIR_LOROM)/$*.asm
	@cat $(BUILDDIR_LOROM)/$*.c.asm >> $(BUILDDIR_LOROM)/$*.asm
	@$(AS) $(ASFLAGS) $@ $(BUILDDIR_LOROM)/$*.asm

# ASM compilation for LoROM (core source/ + non-core contrib/)
# Each object keeps the text it was assembled from beside it (X-asm.text.asm,
# as each C object keeps X.c.asm): opensnes-rom place and check read the
# call graph of the linked objects from their texts (L4 static frames).
$(BUILDDIR_LOROM)/%-asm.o: $(SRCDIR)/%.asm | $(BUILDDIR_LOROM)
	@echo "[AS-LOROM] $<"
	@$(AS) $(ASFLAGS) $@ $<
	@cp $< $(@:.o=.text.asm)
$(BUILDDIR_LOROM)/%-asm.o: $(CONTRIBDIR)/%.asm | $(BUILDDIR_LOROM)
	@echo "[AS-LOROM-CONTRIB] $<"
	@$(AS) $(ASFLAGS) $@ $<
	@cp $< $(@:.o=.text.asm)

$(BUILDDIR_LOROM):
	@mkdir -p $(BUILDDIR_LOROM)

#------------------------------------------------------------------------------
# HiROM Build
#------------------------------------------------------------------------------

hirom: $(OBJECTS_HIROM) $(BUILDDIR_HIROM)/symbols.txt
	@echo "[DONE] HiROM library: $(BUILDDIR_HIROM)/"

$(BUILDDIR_HIROM)/symbols.txt: $(OBJECTS_HIROM)
	$(call LABEL_INDEX,$(BUILDDIR_HIROM))


# C compilation for HiROM
$(BUILDDIR_HIROM)/%.o: $(SRCDIR)/%.c $(MEMMAP_HIROM) | $(BUILDDIR_HIROM)
	@echo "[CC-HIROM] $<"
	$(LINT_C)
	@$(CC) $(CFLAGS) $< -o $(BUILDDIR_HIROM)/$*.c.asm
	@echo '.include "memmap_hirom.inc"' > $(BUILDDIR_HIROM)/$*.asm
	@echo '' >> $(BUILDDIR_HIROM)/$*.asm
	@cat $(BUILDDIR_HIROM)/$*.c.asm >> $(BUILDDIR_HIROM)/$*.asm
	@$(AS) $(ASFLAGS) $@ $(BUILDDIR_HIROM)/$*.asm

# ASM compilation for HiROM (core source/ + non-core contrib/)
$(BUILDDIR_HIROM)/%-asm.o: $(SRCDIR)/%.asm | $(BUILDDIR_HIROM)
	@echo "[AS-HIROM] $<"
	@$(AS) -D HIROM $(ASFLAGS) $@ $<
	@cp $< $(@:.o=.text.asm)
$(BUILDDIR_HIROM)/%-asm.o: $(CONTRIBDIR)/%.asm | $(BUILDDIR_HIROM)
	@echo "[AS-HIROM-CONTRIB] $<"
	@$(AS) -D HIROM $(ASFLAGS) $@ $<
	@cp $< $(@:.o=.text.asm)

$(BUILDDIR_HIROM):
	@mkdir -p $(BUILDDIR_HIROM)

#------------------------------------------------------------------------------
# SA-1 Build (same bank layout as LoROM, uses memmap_sa1.inc)
#------------------------------------------------------------------------------

sa1: $(OBJECTS_SA1) $(BUILDDIR_SA1)/symbols.txt
	@echo "[DONE] SA-1 library: $(BUILDDIR_SA1)/"

$(BUILDDIR_SA1)/symbols.txt: $(OBJECTS_SA1)
	$(call LABEL_INDEX,$(BUILDDIR_SA1))


# C compilation for SA-1
$(BUILDDIR_SA1)/%.o: $(SRCDIR)/%.c $(MEMMAP_SA1) | $(BUILDDIR_SA1)
	@echo "[CC-SA1] $<"
	$(LINT_C)
	@$(CC) $(CFLAGS) $< -o $(BUILDDIR_SA1)/$*.c.asm
	@echo '.include "memmap_sa1.inc"' > $(BUILDDIR_SA1)/$*.asm
	@echo '' >> $(BUILDDIR_SA1)/$*.asm
	@cat $(BUILDDIR_SA1)/$*.c.asm >> $(BUILDDIR_SA1)/$*.asm
	@$(AS) $(ASFLAGS) $@ $(BUILDDIR_SA1)/$*.asm

# ASM compilation for SA-1 (core source/ + non-core contrib/)
$(BUILDDIR_SA1)/%-asm.o: $(SRCDIR)/%.asm | $(BUILDDIR_SA1)
	@echo "[AS-SA1] $<"
	@$(AS) -D SA1 $(ASFLAGS) $@ $<
	@cp $< $(@:.o=.text.asm)
$(BUILDDIR_SA1)/%-asm.o: $(CONTRIBDIR)/%.asm | $(BUILDDIR_SA1)
	@echo "[AS-SA1-CONTRIB] $<"
	@$(AS) -D SA1 $(ASFLAGS) $@ $<
	@cp $< $(@:.o=.text.asm)

$(BUILDDIR_SA1):
	@mkdir -p $(BUILDDIR_SA1)

#------------------------------------------------------------------------------
# SuperFX Build (LoROM-based, uses memmap.inc — same as standard LoROM)
#------------------------------------------------------------------------------

superfx: $(OBJECTS_SUPERFX) $(BUILDDIR_SUPERFX)/symbols.txt
	@echo "[DONE] SuperFX library: $(BUILDDIR_SUPERFX)/"

$(BUILDDIR_SUPERFX)/symbols.txt: $(OBJECTS_SUPERFX)
	$(call LABEL_INDEX,$(BUILDDIR_SUPERFX))


# C compilation for SuperFX
$(BUILDDIR_SUPERFX)/%.o: $(SRCDIR)/%.c $(MEMMAP_SUPERFX) | $(BUILDDIR_SUPERFX)
	@echo "[CC-SUPERFX] $<"
	$(LINT_C)
	@$(CC) $(CFLAGS) $< -o $(BUILDDIR_SUPERFX)/$*.c.asm
	@echo '.include "memmap.inc"' > $(BUILDDIR_SUPERFX)/$*.asm
	@echo '' >> $(BUILDDIR_SUPERFX)/$*.asm
	@cat $(BUILDDIR_SUPERFX)/$*.c.asm >> $(BUILDDIR_SUPERFX)/$*.asm
	@$(AS) -D SUPERFX $(ASFLAGS) $@ $(BUILDDIR_SUPERFX)/$*.asm

# ASM compilation for SuperFX (core source/ + non-core contrib/)
$(BUILDDIR_SUPERFX)/%-asm.o: $(SRCDIR)/%.asm | $(BUILDDIR_SUPERFX)
	@echo "[AS-SUPERFX] $<"
	@$(AS) -D SUPERFX $(ASFLAGS) $@ $<
	@cp $< $(@:.o=.text.asm)
$(BUILDDIR_SUPERFX)/%-asm.o: $(CONTRIBDIR)/%.asm | $(BUILDDIR_SUPERFX)
	@echo "[AS-SUPERFX-CONTRIB] $<"
	@$(AS) -D SUPERFX $(ASFLAGS) $@ $<
	@cp $< $(@:.o=.text.asm)

$(BUILDDIR_SUPERFX):
	@mkdir -p $(BUILDDIR_SUPERFX)

#------------------------------------------------------------------------------
# Clean
#------------------------------------------------------------------------------

clean:
	@echo "[CLEAN] Removing build files..."
	-rm -rf build
	-rm -f $(DRIVER_BIN) $(SM_SPC_BIN)
