#==============================================================================
# OpenSNES Compiler - Makefile
#==============================================================================

# Directories
QBE_DIR := qbe
CPROC_DIR := cproc
WLA_DIR := wla-dx
BIN_DIR := ../bin

# CMake generator
ifeq ($(OS),Windows_NT)
    CMAKE_TYPE = MSYS Makefiles
else
    CMAKE_TYPE = Unix Makefiles
endif

ifeq ($(OS),Windows_NT)
    EXE_EXT := .exe
else
    EXE_EXT :=
endif

# Parallel builds
UNAME := $(shell uname -s)
ifeq ($(OS),Windows_NT)
    MAKEFLAGS := -j$(NUMBER_OF_PROCESSORS)
else ifeq ($(UNAME), Darwin)
    MAKEFLAGS := -j$(shell sysctl -n hw.ncpu)
else ifeq ($(UNAME), Linux)
    MAKEFLAGS := -j$(shell nproc)
endif

# Static linking for release portability
# macOS: Apple forbids static linking with libSystem — always dynamic
# Linux/Windows: static to avoid glibc/DLL dependencies for end users
ifeq ($(UNAME), Darwin)
    STATIC_LDFLAGS :=
    CMAKE_STATIC_FLAGS :=
else
    STATIC_LDFLAGS := -static
    CMAKE_STATIC_FLAGS := -DCMAKE_EXE_LINKER_FLAGS="-static"
endif

.DEFAULT_GOAL := all
.PHONY: all clean install cc65816 cc65816-clean cc65816-install wla wla-clean wla-install

#------------------------------------------------------------------------------
# Main targets
#------------------------------------------------------------------------------

all: cc65816 wla

clean: cc65816-clean wla-clean

install: cc65816-install wla-install

#------------------------------------------------------------------------------
# cc65816 (cproc + QBE) - C compiler for WDC 65816
#------------------------------------------------------------------------------

cc65816: $(QBE_DIR)/qbe $(CPROC_DIR)/cproc-qbe
	@echo "[CC65816] Installing compiler..."
	@mkdir -p $(BIN_DIR)
ifeq ($(OS),Windows_NT)
	@cp $(QBE_DIR)/qbe.exe $(BIN_DIR)/qbe.exe
	@cp $(CPROC_DIR)/cproc-qbe.exe $(BIN_DIR)/cproc-qbe.exe
else
	@# hard links, not second copies (cp where links fail: another file system)
	@ln -f $(QBE_DIR)/qbe $(BIN_DIR)/qbe 2>/dev/null || cp $(QBE_DIR)/qbe $(BIN_DIR)/qbe
	@ln -f $(CPROC_DIR)/cproc-qbe $(BIN_DIR)/cproc-qbe 2>/dev/null || cp $(CPROC_DIR)/cproc-qbe $(BIN_DIR)/cproc-qbe
endif
	@$(MAKE) --no-print-directory $(BIN_DIR)/cc65816$(EXE_EXT)

# The driver: preprocess, cproc-qbe, qbe. One C file, compiled like the two
# programs it runs (a bash script until 2026-10-06).
$(BIN_DIR)/cc65816$(EXE_EXT): cc65816/cc65816.c
	@echo "[CC65816] Building the driver..."
	@mkdir -p $(BIN_DIR)
	clang $(DRIVER_CFLAGS) -o $@ $< $(STATIC_LDFLAGS)

# Host-side warning policy for the toolchain (gaps review item H2, 2026-09-12).
# QBE's own Makefile already builds with -Wall -Wextra -Wpedantic; we keep that
# list and add -O2 (its default has none). cproc gets -O2 -Wall -Wextra; the
# -Wno-* entries silence upstream-style classes only (sign-compare, operator
# precedence, field initialisers, unused parameters, and clang's
# sometimes-uninitialized on a `fatal()` that is not declared noreturn) so
# that the warnings left are ones a fork patch would introduce.
# TOOLCHAIN_WERROR=1 (set on the Linux CI legs) turns them into errors.
QBE_CFLAGS   := -std=c99 -O2 -g -Wall -Wextra -Wpedantic -Wno-missing-field-initializers
CPROC_CFLAGS := -O2 -g -Wall -Wextra -Wno-sign-compare -Wno-bitwise-op-parentheses \
                -Wno-missing-field-initializers -Wno-unused-parameter \
                -Wno-sometimes-uninitialized
DRIVER_CFLAGS := -std=c11 -O2 -g -Wall -Wextra -Wpedantic -D_XOPEN_SOURCE=700 -D_DARWIN_C_SOURCE
ifeq ($(TOOLCHAIN_WERROR),1)
    QBE_CFLAGS   += -Werror
    CPROC_CFLAGS += -Werror
    DRIVER_CFLAGS += -Werror
endif
# SANITIZE=1: ASan + UBSan build of cproc-qbe, QBE and wla-dx (the host-side
# sanitizer job, `make test-sanitizers`). Sanitizer runtimes do not link
# statically, so the static flags give way to the sanitizer link flags;
# -O1 replaces -O2 for readable reports. Rebuild from clean: the objects
# are not flag-tracked.
# COVERAGE=1: clang source-based coverage build of QBE and cproc-qbe (the
# host coverage report, `make coverage-host`, gaps review H7). Profiles land
# where LLVM_PROFILE_FILE points; llvm-profdata/llvm-cov read them back.
# Same caveats as SANITIZE: not static, rebuild from clean afterwards.
ifeq ($(COVERAGE),1)
    DRIVER_CFLAGS += -fprofile-instr-generate -fcoverage-mapping
    COV_FLAGS := -fprofile-instr-generate -fcoverage-mapping
    STATIC_LDFLAGS := $(COV_FLAGS)
    QBE_CFLAGS   := $(filter-out -O2,$(QBE_CFLAGS)) -O0 $(COV_FLAGS)
    CPROC_CFLAGS := $(filter-out -O2,$(CPROC_CFLAGS)) -O0 $(COV_FLAGS)
endif
ifeq ($(SANITIZE),1)
    SAN_FLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer
    DRIVER_CFLAGS += $(SAN_FLAGS)
    STATIC_LDFLAGS := $(SAN_FLAGS)
    CMAKE_STATIC_FLAGS := -DCMAKE_C_FLAGS="$(SAN_FLAGS) -O1 -g" -DCMAKE_EXE_LINKER_FLAGS="$(SAN_FLAGS)"
    QBE_CFLAGS   := $(filter-out -O2,$(QBE_CFLAGS)) -O1 $(SAN_FLAGS)
    CPROC_CFLAGS := $(filter-out -O2,$(CPROC_CFLAGS)) -O1 $(SAN_FLAGS)
endif

# FORCE: always hand over to the submodule's own Makefile, which knows its
# sources. Without it, once qbe / cproc-qbe existed an edit of the fork's
# sources rebuilt nothing and `make compiler` reinstalled the old binary
# (found 2026-09-26 on an emit.c change).
$(QBE_DIR)/qbe: FORCE
	$(MAKE) -C $(QBE_DIR) CC=clang CFLAGS="$(QBE_CFLAGS)" LDFLAGS="$(STATIC_LDFLAGS)"

.PHONY: FORCE
FORCE:

# Generate cproc config.h from template (required for non-Linux platforms)
# Using a template file is more maintainable than multi-line echo commands
$(CPROC_DIR)/config.h: config.h.in
	@echo "[CPROC] Generating config.h for w65816 target..."
	@cp $< $@

$(CPROC_DIR)/cproc-qbe: $(CPROC_DIR)/config.h FORCE
# Only build cproc-qbe (not cproc driver which uses POSIX spawn.h)
# Use clang for consistent builds across all platforms
	$(MAKE) -C $(CPROC_DIR) CC="clang -std=c99" CFLAGS="$(CPROC_CFLAGS)" LDFLAGS="$(STATIC_LDFLAGS)" cproc-qbe

cc65816-clean:
	$(MAKE) -C $(QBE_DIR) clean
	$(MAKE) -C $(CPROC_DIR) clean
	-rm -f $(BIN_DIR)/qbe $(BIN_DIR)/cproc-qbe $(BIN_DIR)/cc65816 $(BIN_DIR)/cc65816.exe
	-rm -f $(CPROC_DIR)/config.h

cc65816-install: cc65816
	@echo "[INSTALL] cc65816 installed to $(BIN_DIR)/"

#------------------------------------------------------------------------------
# WLA-DX (assembler/linker)
#------------------------------------------------------------------------------

# The marker says CMake has configured the tree; it spares a reconfiguration on
# every incremental build.
WLA_BUILT_MARKER := $(WLA_DIR)/.wla-built
WLA_PROGRAMS := wla-65816 wla-spc700 wla-superfx wlalink

wla: $(WLA_BUILT_MARKER)

# FORCE: always hand over to the generated Makefile, which knows the sources.
# Without it, once the marker existed a moved wla-dx pin rebuilt nothing and
# `make compiler` reinstalled the old linker, rc=0 (found 2026-11-30).
$(WLA_BUILT_MARKER): FORCE
	@[ -f $@ ] && [ -f $(WLA_DIR)/Makefile ] || ( cd $(WLA_DIR) && cmake -G "$(CMAKE_TYPE)" -DCMAKE_C_COMPILER=clang $(CMAKE_STATIC_FLAGS) . )
	$(MAKE) -C $(WLA_DIR) $(WLA_PROGRAMS)
	@touch $@

# CMake builds in the source tree, and its make clean left 43 MB behind
# (CMakeFiles/, the table generator, the binaries). git clean -X removes what
# the submodule's .gitignore names and nothing it tracks; the generated top
# Makefiles and ins_tbl_gen/ are untracked and not ignored there, so they are
# named.
wla-clean:
	-cd $(WLA_DIR) && $(MAKE) clean 2>/dev/null || true
	-git -C $(WLA_DIR) clean -fdXq 2>/dev/null || rm -rf $(WLA_DIR)/CMakeCache.txt $(WLA_DIR)/CMakeFiles
	-rm -rf $(WLA_DIR)/Makefile $(WLA_DIR)/byte_tester/Makefile $(WLA_DIR)/ins_tbl_gen
	-rm -f $(WLA_BUILT_MARKER)

wla-install:
	@mkdir -p $(BIN_DIR)
ifeq ($(OS),Windows_NT)
	@cp $(WLA_DIR)/binaries/wla-65816.exe $(WLA_DIR)/binaries/wla-spc700.exe $(WLA_DIR)/binaries/wla-superfx.exe $(WLA_DIR)/binaries/wlalink.exe $(BIN_DIR)/
else
	@for b in wla-65816 wla-spc700 wla-superfx wlalink; do \
		ln -f $(WLA_DIR)/binaries/$$b $(BIN_DIR)/$$b 2>/dev/null || cp $(WLA_DIR)/binaries/$$b $(BIN_DIR)/$$b; done
endif
