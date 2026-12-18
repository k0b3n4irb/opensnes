#==============================================================================
# OpenSNES SDK - Master Makefile
#==============================================================================
#
# Usage:
#   make              Build everything (compiler, tools, library, examples)
#   make compiler     Build compiler only (cc65816/QBE + wla-dx)
#   make tools        Build tools only (font2snes, etc.)
#   make lib          Build library only
#   make examples     Build all examples
#   make clean        Clean all build artifacts
#   make install      Install binaries to bin/
#
#==============================================================================

# Platform detection (parallel builds + release naming)
UNAME := $(shell uname -s)
UNAME_M := $(shell uname -m)
ifeq ($(OS),Windows_NT)
    MAKEFLAGS += -j$(NUMBER_OF_PROCESSORS)
    PLATFORM  := windows
    ARCH      := x86_64
else ifeq ($(UNAME),Darwin)
    MAKEFLAGS += -j$(shell sysctl -n hw.ncpu)
    PLATFORM  := darwin
    ifeq ($(UNAME_M),arm64)
        ARCH := arm64
    else
        ARCH := x86_64
    endif
else
    MAKEFLAGS += -j$(shell nproc)
    PLATFORM  := linux
    ifeq ($(UNAME_M),aarch64)
        ARCH := arm64
    else
        ARCH := $(UNAME_M)
    endif
endif

# Paths
COMPILER_PATH := compiler
TOOLS_PATH    := tools
LIB_PATH      := lib
EXAMPLES_PATH := examples
TESTS_PATH    := tests

RELEASE_DIR := release
# The host's strip(1), for the release zip; another toolchain sets its own.
STRIP ?= strip

# The ROM fixtures (testing/fixtures/README.md): one list, used by tests,
# rom-coverage, test-manifests and test-lib. Until 2026-10-05 the Makefile
# spelled them out in three places and each list was a different subset.
FIXTURES_LIB      := libtests libtests_fx libtests_dsp1 libtests_hirom libtests_gsu libtests_snesmod libtests_sa1_sram libtests_aram libtests_dma_channels libtests_console_blank libtests_region libtests_region_pal libtests_bigrom libtests_rng_preinit libtests_ispal_preinit libtests_wram_dma
FIXTURES_COMPILER := a6_farptr a7_32bit assoc_widen b2_far_ram bswap byte_imm c_features const_div debug_channel digit_asset digit_stem discard_assets discard_define d_quals eq_swap far_bank7f farptr_dp inline_label_cut jump_table kl_byte_shift leaf_frame leaf_split link_long_line link_namespace pack static_dup
FIXTURES_STRESS   := hwmath ppumul openbus bcd sprite_overflow rt32_nmi wait_race koff_hold audio_done audio_nmi audio_note audio_queue audio_timeout race_sweep timing_probe string_block string_nmi world_place dyn_budget dyn_sizes dyn_screen apu_reset apu_send3 apu_exec vram_lag vblank_armed apu_order apu_order7f
# Examples that left the corpus in the 1.0 review (2026-10-15) and keep the
# manifests that read them: twins of PVSnesLib examples, library coverage.
FIXTURES_RETIRED  := tiled metasprite snesmod_music_large mode6 sa1_hello sa1_save superfx_hello superfx_save
FIXTURE_DIRS      := $(addprefix testing/fixtures/,$(FIXTURES_LIB)) \
                     $(addprefix testing/fixtures/compiler/,$(FIXTURES_COMPILER)) \
                     $(addprefix testing/fixtures/stress/,$(FIXTURES_STRESS)) \
                     $(addprefix testing/fixtures/retired_examples/,$(FIXTURES_RETIRED))
# The fixtures that carry their own runtime assertions (a test_*.py beside
# the ROM); the others are asserted by luna manifests (testing/manifests/).
FIXTURE_TESTS     := $(addprefix testing/fixtures/compiler/,$(FIXTURES_COMPILER)) \
                     $(addprefix testing/fixtures/,libtests libtests_fx libtests_dsp1 libtests_hirom libtests_sa1_sram libtests_aram)
# The version of the tree, not the nearest tag: release tags sit on main's
# merge commits, which develop never contains, so `git describe` on develop
# named its zips after v0.17.0. snes.h is held equal to CHANGELOG by
# `make lint-docs`; release.yml still passes VERSION=<tag> explicitly.
VERSION ?= v$(shell sed -n 's/^\#define OPENSNES_VERSION_STRING "\(.*\)"/\1/p' lib/include/snes.h)
ifneq ($(VERSION),)
    RELEASE_NAME := opensnes_$(VERSION)_$(PLATFORM)_$(ARCH)
else
    RELEASE_NAME := opensnes_$(PLATFORM)_$(ARCH)
endif

# Where the test harness and the user-project test write what they keep
# between two steps (testing/lib/luna.py reads the same variable). One root, so
# that `make clean-tmp` removes what a run left behind; `make tests` calls it
# once everything has passed, and keeps it all when a step fails (the
# messages point into it).
OPENSNES_TMP ?= /tmp/opensnes-tests
export OPENSNES_TMP

.DEFAULT_GOAL := all
.PHONY: all clean clean-examples install compiler tools lib examples cli tests test-compiler test-difftest test-tools test-sanitizers test-sanitizers-pass coverage-host coverage-host-pass luna-bench test-toolchain-suites test-link-modules test-bank-spill test-torture fuzz fuzz-replay test-manifests test-pal test-nmi-budget test-wram test-project rom-coverage bench bench-sdk bench-lib bench-twins bench-slots bench-apustream bench-gap bench-place count-sframe count-a1 count-i1 count-i1-calib test-sframe budget asset-budget submodules verify-toolchain hooks check-clean-export clean-tmp lint-commits lint-cproc-widths lint-docs lint-asm-abi lint-vram lint-cppcheck lint docs docs-strict help release release-smoke clean-release clean-all hardware-kit hardware-preflight check-upgrade audio-assets art-assets

#------------------------------------------------------------------------------
# Main targets
#------------------------------------------------------------------------------

all: submodules compiler tools lib examples cli
	@echo ""
	@echo "=========================================="
	@echo "OpenSNES SDK build complete!"
	@echo "=========================================="

clean:
	$(MAKE) -C $(COMPILER_PATH) clean
	$(MAKE) -C $(TOOLS_PATH) clean
	$(MAKE) -C $(LIB_PATH) clean
	$(MAKE) -C $(EXAMPLES_PATH) clean
	-rm -rf bin/ build/difftest/

# Everything the tree regenerates, not only the build: the benchmarks'
# builds (build/), the fuzz corpus and harnesses, the release zips, the
# generated documentation and the tests' temporary files. What is left is
# the sources and the pinned luna (testing/bin/).
clean-all: clean clean-tmp clean-release
	-$(MAKE) -s -C tools/fuzz clean
	-rm -rf build/ docs/build/

install: compiler tools lib cli
	$(MAKE) -C $(COMPILER_PATH) install
	$(MAKE) -C $(TOOLS_PATH) install

# The `opensnes` project CLI (init / build / run / test / doctor / upgrade) is
# a compiled tool since 2026-10-06 (tools/opensnes; it was scripts/opensnes):
# `make tools` builds and installs it in bin/ with the others. The target
# stays as an alias for the habit and for `all`.
cli: tools
	@echo "CLI: bin/opensnes  (run 'bin/opensnes doctor')"

#------------------------------------------------------------------------------
# Components
#------------------------------------------------------------------------------

submodules:
	@git submodule update --init --recursive

verify-toolchain:
	@python3 devtools/verify_toolchain.py

# Lint commit messages from origin/develop..HEAD (override RANGE=... for other ranges).
RANGE ?= origin/develop..HEAD
lint-commits:
	@python3 devtools/lint_commits.py $(RANGE)

# Hard-coded width classes in cproc's QBE emitter, outside qbetype(): a new
# one fails until reviewed against this target (int 2, long 4, pointer 4
# bytes) and added to devtools/cproc_width_sites.txt (compiler audit PF3).
lint-cproc-widths:
	@python3 devtools/check_cproc_widths.py

# Git hooks that run the commit lint before a commit exists and before a
# push leaves (scripts/githooks/). Opt-in: a clone has no hooks until this
# runs once. Two non-conforming subjects reached develop in two days
# (756da353, 0d30ec65) with the lint only in CI, after the push.
# An existing core.hooksPath is left alone (FORCE=1 replaces it).
hooks:
	@cur=$$(git config --get core.hooksPath || true); \
	if [ -n "$$cur" ] && [ "$$cur" != "scripts/githooks" ] && [ "$(FORCE)" != "1" ]; then \
		echo "hooks: core.hooksPath is already set to $$cur, left unchanged (make hooks FORCE=1 to override)"; \
	else \
		git config core.hooksPath scripts/githooks; \
		echo "hooks: core.hooksPath = scripts/githooks (commit-msg, pre-push)"; \
	fi

# Every example built from a clean export of HEAD (git archive, make clean,
# make), the way CI builds it: a file the commit leaves out fails here
# instead of on every CI leg (91419502: five .brr hidden by .gitignore).
# Also run by the pre-push hook on the commit being pushed.
check-clean-export:
	@python3 devtools/check_clean_export.py

# Doc-drift sentinel — version macros, ROADMAP status line, examples count
# across active rules. See devtools/check_doc_drift.py and
# .claude/rules/doc_consistency.md. Wired in CI under .github/workflows/lint.yml.
lint-docs:
	@python3 devtools/check_doc_drift.py

# Static analysis of the host C (gaps review H4): the asset tools' own
# sources and the lib's C. cppcheck needs no compile database, so it
# gates on a recursive-make tree as is. Vendored decoders are suppressed
# (lodepng, stb_image: upstream code with its own noise), the tools'
# version macros (TOOL_VERSION, TOOL_BUILD_DATE, tools/tool.mk) are supplied. The w65816 backend is checked advisory
# only (upstream QBE idioms). First run found a dangling context pointer
# in cmdparser (both copies, removed since), an uninitialised read in aseprite2snes and
# the free-then-fatal paths cppcheck could not see were fatal (noreturn).
# Skips with a note when cppcheck is not installed; CI installs it.
lint-cppcheck:
	@if ! command -v cppcheck >/dev/null 2>&1; then \
		echo "lint-cppcheck: cppcheck not installed, skipped (CI runs it)"; \
	else \
		cppcheck --quiet --enable=warning,performance,portability --error-exitcode=1 --inline-suppr \
			--suppress='*:tools/third_party/lodepng.c' \
			--suppress='*:tools/third_party/stb_image.h' \
			--suppress='*:tools/third_party/cute_tiled.h' \
			-DTOOL_VERSION='"x"' -DTOOL_BUILD_DATE='"x"' \
			-Itools/lib/smconv/src -Itools/third_party tools/*/src tools/lib/*/src tools/third_party \
		&& cppcheck --quiet --enable=warning,performance,portability --error-exitcode=1 --inline-suppr \
			-D__OPENSNES__=1 -Ilib/include lib/source/*.c \
		&& { [ ! -d compiler/qbe/w65816 ] || cppcheck --quiet --enable=warning --inline-suppr compiler/qbe/w65816/*.c || true; } \
		&& echo "lint-cppcheck: OK"; \
	fi

# ASM ↔ C signature ABI consistency. Catches the class of bug that bit us
# at chantier A6+A7 hdmaSetupBank: hand-written ASM reading a param at an
# offset that contradicts the C signature's calling-convention layout.
# See devtools/check_asm_abi.py for the matching rules.
lint-asm-abi:
	@python3 devtools/check_asm_abi.py --quiet
	@python3 devtools/check_asm_abi.py --quiet --source lib/contrib

# VRAM base-alignment linter. BG/sprite VRAM bases are programmed through
# registers that hold only the high address bits, so a misaligned base is
# silently masked (the value you wrote is not the one the PPU uses). Catches that
# silent-failure class statically. See devtools/check_vram_layout.py.
lint-vram:
	@python3 devtools/check_vram_layout.py

# Unit tests of the sentinels and of the luna harness. Until 2026-10-05 only
# the harness's ran locally and the five others only in CI (lint.yml); the
# gate a contributor runs must be the gate CI runs (testing.md).
test-devtools:
	@cd devtools && python3 -m unittest -q test_check_doc_drift test_check_vram_layout
	@python3 devtools/test_check_nmi_wram_race.py
	@python3 devtools/symmap/test_symmap.py
	@python3 devtools/test_asset_budget.py
	@python3 devtools/test_header_arg_checks.py
	@python3 devtools/test_check_submodule_pins.py
	@cd testing && python3 -m unittest -q test_harness

# Aggregate lint target — runs every lint we have. Run before opening a PR.
lint: lint-docs
	@python3 devtools/lint_asm.py
	@$(MAKE) -s test-devtools
	@python3 devtools/check_bank_reads.py --selftest
	@python3 devtools/check_accu_width.py --selftest
	@python3 devtools/check_ci_downloads.py
	@python3 devtools/check_scheduled_workflows.py
	@python3 devtools/check_wram_journal.py
	@python3 devtools/test_check_wram_journal.py >/dev/null
	@python3 devtools/check_corpus_fresh.py
	@$(MAKE) lint-asm-abi
	@$(MAKE) lint-vram
	@$(MAKE) lint-cppcheck
	@$(MAKE) lint-cproc-widths
	@$(MAKE) lint-commits

# The pins are checked after the submodules are updated, not beside them: as two
# prerequisites they ran in parallel (-j), and the first build after a pin
# change read the old checkout and stopped on a drift (2026-12-10).
compiler: submodules
	@python3 devtools/verify_toolchain.py
	$(MAKE) -C $(COMPILER_PATH)
	$(MAKE) -C $(COMPILER_PATH) install

# The 0.x converters, retired: their code is linked into the opensnes-*
# tools (tools/lib/), their binaries are no longer built. A tree that built
# them before still has them in bin/, and the release copies bin/*.
RETIRED_TOOLS := gfx4snes smconv wav2brr tmx2snes aseprite2snes font2snes img2snes palplan

tools: compiler
	$(MAKE) -C $(TOOLS_PATH)
	$(MAKE) -C $(TOOLS_PATH) install
	@rm -f $(foreach t,$(RETIRED_TOOLS),bin/$(t) bin/$(t).exe)

lib: compiler
	$(MAKE) -C $(LIB_PATH)

examples: compiler tools lib
	$(MAKE) -C $(EXAMPLES_PATH)

tests: test-compiler
	@# A compiler binary left instrumented by test-sanitizers / coverage-host
	@# would build every ROM below with ASan (2026-11-07: a partner build failed on it).
	@$(MAKE) -s test-bin-clean
	@# Corpus freshness guard (issue #105): incremental trees have produced
	@# ROMs that differ from clean builds; baselines captured from them get
	@# rejected by CI. Refuse to test a corpus older than the lib outputs.
	@python3 devtools/check_corpus_fresh.py
	@scripts/install-luna.sh
	@# The compiler against C's integer rules, on luna (2026-10-08): first,
	@# because a wrong compiler makes every result below it meaningless.
	@python3 testing/difftest.py
	@python3 testing/difftest_stmt.py
	@python3 testing/luna_runner.py --coverage
	@# Same liveness pass from pseudo-random RAM (fixed seed): a ROM that
	@# reads memory it never initialised passes on luna's zero-fill and
	@# fails here (gaps review item R1; the v0.40.0/v0.41.1 reset-vector
	@# fix class). Report file untouched — the committed one is the
	@# zero-fill pass.
	@python3 testing/luna_runner.py --coverage --power-on random=1
	@python3 testing/luna_runner.py --compare
	@# The same visual baselines must hold from pseudo-random RAM: since
	@# 2026-09-12 every example does (six audio examples cleared VRAM, the
	@# vertical-scroll -1 landed in the lib), so this is a gate, not a report.
	@python3 testing/luna_runner.py --compare --power-on random=1
	@# Measured ROM coverage of the public lib API (luna profile --pc-set):
	@# a public function no example executes must already be in
	@# baselines/never_executed.txt — the ratchet may shrink, never grow
	@# (gaps review item R5). The library fixture is one of the ROMs it
	@# profiles, so the fixtures are built first (rebuilt clean for their own
	@# asserts below).
	@$(MAKE) -s fixtures
	@python3 testing/rom_coverage.py
	@# APU output hashed for every audio example (luna
	@# --audio-out, gaps review R6): a changed hash means "the sound
	@# changed, go listen" — the only audio oracle beyond driver liveness.
	@python3 testing/audio_regress.py
	@# The sound judged, not hashed: ROMs written so that any gap, click,
	@# saturation or voice cut luna audio-check finds is a defect (2026-12-02:
	@# the apuReset() swap, which muted the DSP 10 SPC700 cycles after its key-off).
	@python3 testing/audio_faults.py
	@# The interrupt gate: a NMI forced before EVERY instruction of the 32-bit helpers must not change a result
	@# (luna race-sweep; skipped, loudly, while the pinned luna lacks it). Seen failing 2026-11-10 on the tree before 76adcdb0:
	@# 135 of 141 addresses of the multiply, 193 of 206 of the divide; 0 of 353 now.
	@python3 testing/race_gate.py
	@# The list the second-emulator comparison reads (luna's job, kit's mesen2_screens --corpus) is generated; a stale one fails here.
	@python3 devtools/gen_mesen2_corpus.py --check
	@# The NMI handler must fit in VBlank (~51 800 master cycles), measured
	@# by luna on a representative subset (gaps review R4). `make tests`
	@# proved the handler correct but never short enough.
	@python3 testing/nmi_budget.py
	@# The tilering module's worst frames (characters and tilemap flushed
	@# after the NMI handler) against the vertical blank, NTSC and PAL, and
	@# no lag frame over a lap of scrolling/tile_ring (2026-11-20).
	@python3 testing/tile_ring_budget.py
	@# No VRAM DMA byte outside blank in any example (luna --dma-trace: the
	@# PPU drops such a write silently), and gsuPresent's frames whole,
	@# double-buffered and swapped in blank (2026-09-29).
	@python3 testing/vram_dma_blank.py
	@$(MAKE) -s test-manifests
	@# The per-frame WRAM oracle runs here too, not only in CI. It used to
	@# be a separate target, so `make tests` could be green on a codegen
	@# change that CI then rejected on all five platforms — which is
	@# exactly what happened on 2026-07-22. The gate a contributor is told
	@# to run must be the gate CI runs.
	@python3 testing/wram_regress.py
	@# Runtime fixture ROMs are rebuilt from clean: a stale .sfc built with an
	@# experimental toolchain once produced misleading XPASSes (a6_farptr trap,
	@# 2026-07-04). Each is a single-TU ROM; the clean rebuild costs seconds.
	@# clean and the build are SEPARATE invocations — this Makefile exports
	@# -j, and `clean all` in one command runs both goals concurrently
	@# (clean deleted crt0.o mid-link on the first parallel run).
	@# What each fixture pins is written in testing/fixtures/README.md.
	@for d in $(FIXTURE_TESTS); do \
		$(MAKE) -s -C $$d clean && $(MAKE) -s -C $$d && python3 $$d/test_*.py || exit 1; done
	@# Every immediate of the compiled C at the width the CPU runs it (2026-12-08: `lda.w #sym`
	@# after a byte store's sep #$20 ran the symbol's high byte as an opcode): every
	@# example's, the library's and the fixtures' .c.asm, just built above.
	@python3 devtools/check_accu_width.py
	@python3 devtools/link_modules.py
	@python3 testing/bank_spill.py
	@# L4 static frames (S1, dormant): opensnes-rom place and check --objects on every built example, the
	@# compiler's provoked fault (QBE_SFRAME_FAULT=noedge refused), the tool against the S0 count (seconds).
	@python3 devtools/sframe/test_sframe_link.py --oracle
	@# docs/tools/luna.md must be the pinned luna's own --help (review D3)
	@python3 devtools/gen_luna_doc.py --check
	@$(MAKE) -s test-project
	@# C conformance on the target, the frozen subset (about a minute; the whole suite is
	@# `make test-torture`). It fetches the gcc tests the first time (network; skipped offline
	@# outside CI). Shown to fail with fdcda7c8 and ee5b8636 undone (testing/torture/README.md).
	@python3 testing/torture/run.py --quick
	@# The three measured benches the CI runs after `make tests` (opensnes_build.yml):
	@# they were not here, so a green `make tests` could be red there (2026-11-08: a new
	@# label in WaitForVBlank read as 357 226 cycles of "idle" in libbench). About 20 s.
	@python3 devtools/cyclecount/bench.py
	@python3 devtools/sdkbench/run.py --check
	@python3 devtools/libbench/run.py --check
	@# C against hand-written assembly: no routine may get slower than its baseline.
	@python3 devtools/gapbench/run.py --check
	@$(MAKE) -s clean-tmp
	@# The commit gate of a Claude Code session reads this tree's marker. Written
	@# here, once every check above has passed, and nowhere else (2026-12-04).
	@bash .claude/hooks/write-test-marker.sh "$(CURDIR)" || echo "note: pass marker not written"
	@echo "ALL CHECKS PASSED (luna)"

# What the tests leave in the temporary directory: $(OPENSNES_TMP), the files
# of QBE's suite that it never removes, and the pass markers of earlier days
# (written at the end of `make tests` by .claude/hooks/write-test-marker.sh, one
# per working tree; today's stay, the pre-commit hook reads this tree's).
clean-tmp:
	@rm -rf $(OPENSNES_TMP)
	@rm -f /tmp/qbe.zzzz.*
	@for f in /tmp/opensnes_tests_passed_*; do \
		case "$$f" in /tmp/opensnes_tests_passed_$$(date +%Y-%m-%d)_*) continue;; esac; \
		[ -e "$$f" ] && rm -f "$$f"; done; true

# The VBlank time budget on its own (gaps review R4): the same gate `make
# tests` runs, handy while tuning the NMI handler. `--report` prints the
# numbers without failing.
test-nmi-budget:
	@scripts/install-luna.sh
	@python3 testing/nmi_budget.py

# PAL pass (gaps review R2): the whole corpus booted at 312 lines / 50 Hz
# (luna --force-region pal), the lib fixture asserting getRegion() /
# isPAL(), and the games built as PAL cartridges playing their manifests. Not in `make tests` (a second corpus pass for one video
# standard); the weekly `pal.yml` workflow runs it, and so should anyone
# touching V-timer, frame-budget or region code.
# Scripted game manifests replayed on PAL builds of their game (test-pal).
PAL_GAME_MANIFESTS := state_blocks movement_breakout state_breakout_game_over \
                      movement_rooftop_run movement_shmup movement_rpg

# The examples' sounds (contributor-only): the tracker modules composed for
# OpenSNES and the synthesized samples, written where the examples read
# them. Needs ffmpeg.
audio-assets:
	@python3 devtools/audio_assets/build.py

# The examples' Néo-Lumen level data, written from assets/neo-lumen/ (a
# generator like audio-assets: its outputs are committed).
art-assets:
	@python3 devtools/art_assets/build.py

test-pal:
	@scripts/install-luna.sh
	@python3 testing/luna_runner.py --coverage --region pal
	@# The fixture is not built by `make` (only by `make tests`): the weekly
	@# pal.yml job never got past this line until 2026-09-26.
	@$(MAKE) -s -C testing/fixtures/libtests
	@python3 testing/fixtures/libtests/test_libtest.py --region pal
	@# The games play their own scripted manifests on a PAL console
	@# (2026-10-03): the NTSC-built ROMs with `region = "pal"` in the
	@# manifest (luna v1.31.0; `force_region` before it; an import cartridge
	@# on a PAL machine), and `stat78 = $$13` asserted so a manifest that ran at
	@# 60 Hz fails. The manifests are the NTSC ones, generated here so the two
	@# sets cannot drift. No rebuild.
	@rm -rf testing/manifests_pal && mkdir -p testing/manifests_pal
	@set -e; for m in $(PAL_GAME_MANIFESTS); do \
	    sed -E '/^rom = /a region = "pal"' testing/manifests/$$m.toml > testing/manifests_pal/$$m.toml; \
	    printf '\n[asserts.ppu]\nstat78 = 0x13\n' >> testing/manifests_pal/$$m.toml; \
	    grep -q '^region = "pal"' testing/manifests_pal/$$m.toml || { echo "test-pal: $$m has no rom line to anchor region"; exit 1; }; \
	done
	@testing/bin/luna test --jobs $$(nproc) testing/manifests_pal/*.toml
	@# ROM_REGION itself (header $$FFD9 = $$02): one game built as a PAL
	@# cartridge must be PAL for luna with nothing forced, and play its
	@# manifest. The NTSC build is restored afterwards.
	@set -e; g=blocks; m=state_blocks; \
	    $(MAKE) -s -C examples/games/$$g ROM_REGION=pal TARGET=$${g}_pal.sfc >/dev/null; \
	    testing/bin/luna state examples/games/$$g/$${g}_pal.sfc --until-frame 1 --out - 2>/dev/null \
	        | grep -q '"region": "Pal"' || { echo "test-pal: $${g}_pal.sfc is not a PAL cartridge for luna"; exit 1; }; \
	    mkdir -p testing/manifests_pal/header; \
	    sed -E 's#(examples/games/[a-z0-9_]+/)([a-z0-9_]+)\.sfc#\1\2_pal.sfc#; s#"\.\./\.\./#"../../../#' testing/manifests/$$m.toml > testing/manifests_pal/header/$$m.toml; \
	    printf '\n[asserts.ppu]\nstat78 = 0x13\n' >> testing/manifests_pal/header/$$m.toml; \
	    testing/bin/luna test testing/manifests_pal/header/$$m.toml; \
	    rm -f examples/games/$$g/$${g}_pal.sfc examples/games/$$g/$${g}_pal.sym; \
	    $(MAKE) -s -C examples/games/$$g >/dev/null

# User-project test story (init → build → test-update → test → FAIL path),
# exactly as a user runs it. Was CI-only until 2026-09-11, when a harness
# rename broke the project test runner and `make tests` stayed green — the gate a
# contributor runs must include everything CI runs. The deliberately wrong
# assert must make `make test` exit non-zero. The sed is done in Python so
# the target behaves the same on macOS (BSD sed) and Linux.
TEST_PROJECT_DIR ?= $(OPENSNES_TMP)/opensnes_test_project
test-project:
	@rm -rf $(TEST_PROJECT_DIR)
	@OPENSNES_HOME=$(CURDIR) bin/opensnes init $(TEST_PROJECT_DIR) --template game >/dev/null
	@OPENSNES_HOME=$(CURDIR) $(MAKE) -s -C $(TEST_PROJECT_DIR) >/dev/null
	@OPENSNES_HOME=$(CURDIR) $(MAKE) -s -C $(TEST_PROJECT_DIR) test-update >/dev/null
	@OPENSNES_HOME=$(CURDIR) $(MAKE) -s -C $(TEST_PROJECT_DIR) test
	@sed -i 's/^player_x = 112$$/player_x = 9999/' $(TEST_PROJECT_DIR)/test/boot.toml
	@if OPENSNES_HOME=$(CURDIR) $(MAKE) -s -C $(TEST_PROJECT_DIR) test >/dev/null 2>&1; then \
		echo "ERROR: broken assert did not fail 'make test'"; exit 1; fi
	@if (cd $(TEST_PROJECT_DIR) && OPENSNES_HOME=$(CURDIR) $(CURDIR)/bin/opensnes release -q) >/dev/null 2>&1; then \
		echo "ERROR: 'opensnes release' shipped a ROM whose test fails"; exit 1; fi
	@test ! -e $(TEST_PROJECT_DIR)/release || { echo "ERROR: a refused release wrote release/"; exit 1; }
	@sed -i 's/^player_x = 9999$$/player_x = 112/' $(TEST_PROJECT_DIR)/test/boot.toml
	@(cd $(TEST_PROJECT_DIR) && OPENSNES_HOME=$(CURDIR) $(CURDIR)/bin/opensnes release -q --tag v1.0) >/dev/null 2>&1 \
		|| { echo "ERROR: 'opensnes release' failed on a healthy project"; exit 1; }
	@cmp -s $(TEST_PROJECT_DIR)/release/opensnes_test_project-v1.0.sfc $(TEST_PROJECT_DIR)/opensnes_test_project.sfc \
		|| { echo "ERROR: the released ROM is not the built one"; exit 1; }
	@bin/opensnes-rom inspect -q $(TEST_PROJECT_DIR)/release/opensnes_test_project-v1.0.sfc >/dev/null
	@(cd $(TEST_PROJECT_DIR) && OPENSNES_HOME=$(CURDIR) $(CURDIR)/bin/opensnes budget 2>/dev/null) | grep -q 'C variables' \
		|| { echo "ERROR: 'opensnes budget' printed no report"; exit 1; }
	@# A ROM the post-link check refuses does not survive: a second make
	@# must fail again, not say "Built" (audit 1.0, 04-3; .DELETE_ON_ERROR).
	@rm -f $(TEST_PROJECT_DIR)/opensnes_test_project.sfc
	@for i in 1 2; do \
		if OPENSNES_HOME=$(CURDIR) $(MAKE) -s -C $(TEST_PROJECT_DIR) RAM_FAIL_THRESHOLD=8190 >/dev/null 2>&1; then \
			echo "ERROR: make $$i exited 0 on a ROM opensnes-rom check refuses"; exit 1; fi; \
		test ! -e $(TEST_PROJECT_DIR)/opensnes_test_project.sfc \
			|| { echo "ERROR: a ROM the check refused stayed on disk"; exit 1; }; \
	done
	@OPENSNES_HOME=$(CURDIR) $(MAKE) -s -C $(TEST_PROJECT_DIR) >/dev/null
	@# A module left out of LIB_MODULES: the failed link names it.
	@sed -i 's/^LIB_MODULES *:=.*/LIB_MODULES := math/' $(TEST_PROJECT_DIR)/Makefile
	@printf '#include <snes.h>\nint main(void) { setMode(BG_MODE1, 0); for (;;) {} return 0; }\n' > $(TEST_PROJECT_DIR)/main.c
	@if OPENSNES_HOME=$(CURDIR) $(MAKE) -s -C $(TEST_PROJECT_DIR) > $(TEST_PROJECT_DIR)/link.log 2>&1; then \
		echo "ERROR: a project without console linked setMode"; exit 1; fi
	@grep -q 'setMode is in the library module console: add console to LIB_MODULES' $(TEST_PROJECT_DIR)/link.log \
		|| { cat $(TEST_PROJECT_DIR)/link.log; echo "ERROR: the failed link did not name the console module"; exit 1; }
	@# CFLAGS reaches the clang syntax check as it reaches the compiler
	@# (2026-12-04: a project configured by -D failed its check on its own
	@# #error, and a branch behind a -D was never checked).
	@sed -i 's/^LIB_MODULES *:=.*/LIB_MODULES := console/' $(TEST_PROJECT_DIR)/Makefile
	@sed -i 's/^include .*common\.mk.*/CFLAGS += -DNEEDED=1\n&/' $(TEST_PROJECT_DIR)/Makefile
	@printf '#include <snes.h>\n#ifndef NEEDED\n#error NEEDED is not defined\n#endif\n#ifdef TRIAL\nstatic void trial(void) { int unused; }\n#endif\nint main(void) { consoleInit(); for (;;) { WaitForVBlank(); } return 0; }\n' > $(TEST_PROJECT_DIR)/main.c
	@OPENSNES_HOME=$(CURDIR) $(MAKE) -s -C $(TEST_PROJECT_DIR) > $(TEST_PROJECT_DIR)/lint.log 2>&1 \
		|| { cat $(TEST_PROJECT_DIR)/lint.log; echo "ERROR: the syntax check did not see the project's -D"; exit 1; }
	@if command -v clang >/dev/null 2>&1; then \
		if OPENSNES_HOME=$(CURDIR) $(MAKE) -s -C $(TEST_PROJECT_DIR) CFLAGS="-DNEEDED=1 -DTRIAL" > $(TEST_PROJECT_DIR)/lint.log 2>&1; then \
			echo "ERROR: the syntax check skipped the branch a -D selects"; exit 1; fi; \
		grep -q 'unused variable' $(TEST_PROJECT_DIR)/lint.log \
			|| { cat $(TEST_PROJECT_DIR)/lint.log; echo "ERROR: that build failed for another reason"; exit 1; }; \
	fi
	@echo "user-project test story: OK (incl. the FAIL path, a refused ROM, a missing module, release and budget, CFLAGS in the syntax check)"

# Measured lib API coverage on its own (the `tests` target runs the check).
rom-coverage: fixtures
	@python3 testing/rom_coverage.py

# Build every ROM fixture (no clean: test-lib rebuilds the asserted ones clean).
fixtures:
	@for d in $(FIXTURE_DIRS); do $(MAKE) -s -C $$d || exit 1; done

# Clean example build artifacts only — keeps the toolchain binaries in bin/
# (a full `make clean` wipes bin/ and forces a compiler rebuild).
clean-examples:
	$(MAKE) -C $(EXAMPLES_PATH) clean

# Compile-time cc65816 C→ASM pattern checks (no emulator needed).
test-compiler:
	@python3 devtools/compiler-tests/run.py

# Differential test of the compiler: random integer expressions compiled by
# cc65816 and run on luna in four shapes (globals, literals, parameters,
# locals), against a model of C's integer rules that clang checks under a
# 16-bit-int target. The gate is a fixed set (the expressions that found the
# six defects of 2026-10-08, pinned, and fifteen seeds); hunting is
# `make test-difftest SEEDS=1000-1999` (about 35 seeds a second for the
# expressions, 25 for the programs).
test-difftest:
	@scripts/install-luna.sh
	@python3 testing/difftest.py $(if $(SEEDS),--seeds $(SEEDS))
	@# ...and on small programs: loops, arrays, a struct, pointers, against
	@# an interpreter that evaluates with the same model (2026-10-08).
	@python3 testing/difftest_stmt.py $(if $(SEEDS),--seeds $(SEEDS))

# Golden-output tests for every asset tool. Byte-compares tool output
# against committed goldens — needs `make tools` first. Also the CI job
# `tools-golden` (lint.yml) runs exactly this target (review P4).
test-tools:
	@python3 devtools/check_tool_versions.py
	@python3 tools/opensnes-sample/tests/run_golden.py
	@python3 tools/opensnes-music/tests/run_golden.py
	@python3 tools/opensnes-rom/tests/run_golden.py
	@python3 tools/opensnes-sprite/tests/run_golden.py
	@python3 tools/opensnes-tileset/tests/run_golden.py
	@python3 tools/opensnes-level/tests/run_golden.py
	@python3 tools/opensnes-text/tests/run_golden.py
	@python3 tools/opensnes-palette/tests/run_golden.py
	@python3 tools/opensnes-image/tests/run_golden.py
	@python3 tools/opensnes-save/tests/run_golden.py
	@python3 tools/opensnes-tilering/tests/run_golden.py
	@python3 tools/opensnes-apustream/tests/run_golden.py
	@python3 tools/opensnes/tests/run_golden.py

# Host-side sanitizer pass (gaps review H3, 2026-09-12). Rebuilds cproc-qbe,
# QBE, wla-dx and the asset tools from clean with ASan + UBSan (SANITIZE=1:
# compiler/Makefile and tools/*/Makefile swap -static and -O2 for the
# sanitizer flags), then runs everything that exercises them: the compiler
# fixtures, the lib build, the tool goldens and the whole example corpus.
# halt_on_error turns every report into a non-zero exit, so one finding
# fails the target; leaks are not checked (one-shot processes). The first
# run found seven bugs in five programs (wla-65816 read before its token
# buffer on one-character macro labels, wlalink READ_T signed-shift
# overflow, QBE memset on a NULL table, smconv int stores through u16
# fields and negative shifts in the BRR encoder, wav2brr negative shift,
# tmx2snes offsetof through NULL). The pass swaps SANITIZED binaries into
# bin/; the target restores the normal ones at the end, pass or fail (a
# sanitized cproc-qbe left behind made a partner build fail on LeakSanitizer,
# 2026-11-07), so the tree is usable again when it returns.
SAN_ENV := ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
# No compiler binary of bin/ carries the ASan runtime. BIN_CLEAN_FILES is
# overridable so that the check can be seen failing on a file that does.
BIN_CLEAN_FILES ?= bin/qbe bin/cproc-qbe bin/cc65816 bin/wla-65816
test-bin-clean:
	@bad=0; for f in $(BIN_CLEAN_FILES); do \
		[ -f "$$f" ] || continue; \
		if grep -q -a __asan_init "$$f"; then echo "FAIL: $$f carries the ASan runtime (run make clean && make)"; bad=1; fi; \
	done; \
	[ $$bad -eq 0 ] && echo "OK: no instrumented compiler binary in bin/" || exit 1

# C conformance on the target: the programs of gcc.c-torture/execute, built by cc65816
# and run on luna (about 25 minutes, so weekly in torture.yml and not in `make tests`).
# The first time: python3 testing/torture/run.py --fetch  (clones the tests, GPL, never committed).
test-torture:
	@python3 testing/torture/run.py

test-sanitizers:
	@$(MAKE) test-sanitizers-pass; rc=$$?; \
	  echo "test-sanitizers: restoring the normal binaries (make clean && make)"; \
	  $(MAKE) clean >/dev/null && $(MAKE) >/dev/null || { echo "test-sanitizers: the restoring build FAILED, bin/ is not usable"; exit 1; }; \
	  exit $$rc

test-sanitizers-pass:
	$(MAKE) -C $(COMPILER_PATH) clean
	$(MAKE) -C $(TOOLS_PATH) clean
	$(MAKE) -C $(LIB_PATH) clean
	$(MAKE) -C $(EXAMPLES_PATH) clean
	$(MAKE) SANITIZE=1 compiler tools
	$(SAN_ENV) python3 devtools/compiler-tests/run.py
	$(SAN_ENV) $(MAKE) SANITIZE=1 lib
	$(SAN_ENV) $(MAKE) SANITIZE=1 test-tools
	$(SAN_ENV) $(MAKE) SANITIZE=1 examples
	$(SAN_ENV) $(MAKE) test-toolchain-suites
	$(MAKE) -s fuzz-replay
	@echo "SANITIZERS: OK — cproc-qbe, qbe, wla-dx and the asset tools ran the fixtures, the lib, the goldens, the corpus and the upstream suites without an ASan/UBSan report"

# Host coverage of the compiler (gaps review H7): QBE and cproc-qbe rebuilt
# with clang source-based coverage (COVERAGE=1), the compiler fixtures and
# the lib build run through them, then llvm-cov reports line coverage —
# the whole tree first, then the files this fork owns (the w65816 backend
# and cproc's target/IR-emission side). A report, not a gate: the numbers
# are the map of what the fixtures never reach. Leaves instrumented
# binaries in bin/ during the run; the target restores the normal ones.
LLVM_PROFDATA ?= $(shell command -v llvm-profdata || command -v llvm-profdata-18 || ls /usr/lib64/llvm*/bin/llvm-profdata 2>/dev/null | tail -1)
LLVM_COV      ?= $(shell command -v llvm-cov || command -v llvm-cov-18 || ls /usr/lib64/llvm*/bin/llvm-cov 2>/dev/null | tail -1)
COV_DIR       := /tmp/opensnes_coverage
coverage-host:
	@$(MAKE) coverage-host-pass; rc=$$?; \
	  echo "coverage-host: restoring the normal binaries (make clean && make)"; \
	  $(MAKE) clean >/dev/null && $(MAKE) >/dev/null || { echo "coverage-host: the restoring build FAILED, bin/ is not usable"; exit 1; }; \
	  exit $$rc

coverage-host-pass:
	@test -n "$(LLVM_PROFDATA)" -a -n "$(LLVM_COV)" || { echo "coverage-host: llvm-profdata / llvm-cov not found (install llvm)"; exit 1; }
	$(MAKE) -C $(COMPILER_PATH) clean
	$(MAKE) -C $(LIB_PATH) clean
	rm -rf $(COV_DIR) && mkdir -p $(COV_DIR)
	$(MAKE) COVERAGE=1 compiler
	LLVM_PROFILE_FILE=$(COV_DIR)/fixtures-%p.profraw python3 devtools/compiler-tests/run.py
	LLVM_PROFILE_FILE=$(COV_DIR)/lib-%p.profraw $(MAKE) lib
	$(LLVM_PROFDATA) merge -sparse $(COV_DIR)/*.profraw -o $(COV_DIR)/merged.profdata
	$(LLVM_COV) report compiler/qbe/qbe -object compiler/cproc/cproc-qbe -instr-profile=$(COV_DIR)/merged.profdata > $(COV_DIR)/report_all.txt
	$(LLVM_COV) report compiler/qbe/qbe -object compiler/cproc/cproc-qbe -instr-profile=$(COV_DIR)/merged.profdata \
		-ignore-filename-regex='(cproc/(cpp|decl|expr|init|map|pp|scan|siphash|stmt|token|tree|util)\.c|qbe/(abi|alias|amd64|arm64|rv64|cfg|copy|fold|gcm|gvn|live|load|main|mem|parse|rega|simpl|spill|ssa|util)|test/)' > $(COV_DIR)/report_fork.txt
	@echo "== coverage: fork-owned files (w65816 backend, cproc target side)"; cat $(COV_DIR)/report_fork.txt
	@echo "== coverage: whole tree in $(COV_DIR)/report_all.txt"; tail -1 $(COV_DIR)/report_all.txt
	$(LLVM_COV) export compiler/qbe/qbe -object compiler/cproc/cproc-qbe -instr-profile=$(COV_DIR)/merged.profdata -format=lcov > $(COV_DIR)/coverage.lcov
	@echo "COVERAGE: reports in $(COV_DIR) (report_all.txt, report_fork.txt, coverage.lcov) — instrumented binaries left in bin/, run make clean && make"

# luna bench over the whole corpus (gaps review R8): luna's own anomaly scan
# — crashes, freezes, dead APU, missing firmware — with one markdown bug file
# per finding. It wants a flat directory, so the ROMs are collected first.
# Only a "bug" verdict fails the target; "suspect" is luna's word for a
# screen that never changes while the CPU runs, which is what most examples
# do on purpose (first run 2026-09-15: 28 ok, 0 bug, 57 suspect), and
# "firmware" is a chip ROM luna cannot find (dsp1b.rom is never in CI: the
# DSP-1 example comes out 🔑, not ❌, since luna v1.40.0). The
# report is the artifact to read. Nightly in luna-bench.yml; locally when a
# luna release lands.
BENCH_ROMS := /tmp/opensnes_bench_roms
BENCH_OUT  := /tmp/opensnes_bench
luna-bench:
	@scripts/install-luna.sh
	@rm -rf $(BENCH_ROMS) && mkdir -p $(BENCH_ROMS)
	@for m in $$(git ls-files 'examples/**/main.c' 'examples/*/*/main.c'); do d=$$(dirname $$m); \
		for r in $$d/*.sfc; do [ -f "$$r" ] && cp "$$r" "$(BENCH_ROMS)/$$(echo $$d | sed 's|examples/||; s|/|_|g').sfc"; done; done; \
		echo "luna-bench: $$(ls $(BENCH_ROMS) | wc -l) ROMs"
	testing/bin/luna bench $(BENCH_ROMS) --out $(BENCH_OUT) -f $${BENCH_FRAMES:-600} --jobs 0
	@[ -f $(BENCH_OUT)/report.md ] || { echo "luna-bench: no report.md under $(BENCH_OUT)"; exit 1; }; \
		grep -m1 '^\*\*Summary:' $(BENCH_OUT)/report.md; \
		bugs=$$(grep -l '^# ❌' $(BENCH_OUT)/bugs/*.md 2>/dev/null); n=$$(echo "$$bugs" | grep -c .); \
		echo "luna-bench: $$n bug verdict(s) under $(BENCH_OUT)/bugs"; \
		for f in $$bugs; do head -1 $$f; done; [ "$$n" -eq 0 ]

# The upstream test suites of the three toolchain submodules, run on the
# fork's own binaries against known-fail ratchets (gaps review H1,
# devtools/toolchain-suites/*.txt). cproc: 63/170 expected (16-bit int, rodata
# sectioning); QBE: 56/56 on the host target — the one execution test of the
# shared passes the fork patched; wla-dx: 31/32 (base_test_1 is the .BASE
# divergence the fork carries on purpose). Also run at the end of
# test-sanitizers, so CI exercises the suites under ASan + UBSan.
test-toolchain-suites:
	@python3 devtools/toolchain_suites.py

# Every lib module links — alone with its declared dependencies (a missing
# _DEP_ in make/common.mk fails here, not in a user's project) and in two
# all-together groups (a module no example lists still gets built). Gaps
# review L2a; first run found seven undeclared dependencies and a fixed32
# operand WLA sized as direct page. Also runs inside `make tests`.
test-link-modules:
	@python3 devtools/link_modules.py

# Code that does not fit bank $00 must run from the next banks (issue #168,
# 2026-10-10): four examples rebuilt with bank $00 given no room, compared
# frame for frame with the normal build. Also runs inside `make tests`.
test-bank-spill:
	@python3 testing/bank_spill.py

# Fuzzing the asset parsers (gaps review H5): libFuzzer harnesses under
# tools/fuzz/ for lodepng (gfx4snes, img2snes) and smconv's IT loader,
# built with ASan + UBSan. `fuzz` runs each for FUZZ_SECONDS from the golden
# fixtures (fuzz.yml — on tools/ changes and weekly — gives it 600 s per target);
# `fuzz-replay` runs the committed regression inputs under
# tools/fuzz/crashes/ once — cheap, part of test-sanitizers.
FUZZ_SECONDS ?= 60
fuzz:
	@$(MAKE) -s -C tools/fuzz run FUZZ_SECONDS=$(FUZZ_SECONDS)

fuzz-replay:
	@$(MAKE) -s -C tools/fuzz replay

# Native `luna test` manifests (issue #181) — probes migrated off the Python
# harness onto luna's own manifest runner (the luna-first direction). Builds
# the stress ROMs, then runs the manifests through `luna test` (exit 0/1/2).
test-manifests: fixtures
	@testing/bin/luna test --jobs 0 \
		$(foreach s,$(FIXTURES_STRESS),testing/fixtures/stress/$(s)/$(s).toml) \
		testing/manifests
	@# The three SNESMOD transitions at sixteen press phases: a press/SPC700
	@# race shows on some frames only (8 of 161 for the 2026-09-26 key-off
	@# defect), so one press frame per manifest sees it by luck.
	@python3 testing/phase_sweep.py
	@# Power-cycle chains (a_/b_ sram, d_/e_ SA-1 BW-RAM, f_/g_ Super FX) write a .srm the next
	@# manifest reads: luna >= v1.30.1 runs manifests chained by a battery
	@# file in order inside the parallel batch (they sat in a serial
	@# power_cycle/ pass from 2026-09-27 until then).

# WRAM-state regression ("did my change alter invisible runtime state?").
# CI-gated on every example, both arches (the old arch-dependent pair was a
# stale-luna artefact, re-verified 2026-08-09); the stack's pages are left
# out. Re-baseline after an intentional change with
# `python3 testing/wram_regress.py --update` (same commit).
test-wram:
	@python3 testing/wram_regress.py

# PPU resource-budget report (VRAM/CGRAM/OAM footprint per example, via luna).
# The PPU-side twin of symmap's bank $00 / C-RAM checks. Report-only; pairs
# with docs/craft/planning.md. `make budget ARGS="--only mode2"` to focus.
budget:
	@python3 testing/budget.py $(ARGS)

# Static asset-budget report (VRAM/CGRAM weight of the converted graphics on
# disk, no ROM run). The build-time twin of `make budget`: that measures the
# runtime footprint via luna, this weighs the assets you built. Report-only —
# an inventory upper bound, not a gate. `make asset-budget ARGS="--only mode1"`.
asset-budget:
	@python3 devtools/asset_budget.py $(ARGS)

# Compiler cycle-count regression guard (static estimate vs committed baseline).
bench:
	@python3 devtools/cyclecount/bench.py

# The same C built by OpenSNES and by PVSnesLib, timed on luna: cycles, code
# size and stack depth per workload (the measured table of
# docs/BENCHMARK.md). With PVSNESLIB_HOME set PVSnesLib is measured again;
# without, its figures come from devtools/sdkbench/pvsneslib_reference.json.
# CHECK=1 is the CI gate (OpenSNES against baseline.json), UPDATE=1 rewrites
# the committed files.
bench-sdk:
	@scripts/install-luna.sh
	@python3 devtools/sdkbench/run.py $(if $(CHECK),--check) $(if $(UPDATE),--update)

# The same library calls through OpenSNES and through PVSnesLib, timed on
# luna: what a frame's worth of pad reads, scrolls, sprites, DMA and text
# costs with each (the table of docs/PERF.md). Same switches as bench-sdk.
bench-lib:
	@scripts/install-luna.sh
	@python3 devtools/libbench/run.py $(if $(CHECK),--check) $(if $(UPDATE),--update)

# The examples both SDKs have, run side by side on luna with the same input:
# master cycles of work per frame. Needs PVSNESLIB_HOME with its examples
# built; a report, no gate (the twins are ports, not the same source).
bench-twins:
	@scripts/install-luna.sh
	@python3 devtools/twinbench/run.py $(if $(DETAIL),--detail)

# Sprites at fixed VRAM slots against the dynamic engine, on luna: cycles per
# frame, frames to drain a burst, writes lost outside the blank. A report, no
# gate (devtools/slotbench/README.md).
bench-slots:
	@scripts/install-luna.sh
	@python3 devtools/slotbench/run.py
	@python3 devtools/slotbench/scale.py

# The apustream module on a generated stream, on luna: bytes a frame, the
# vblank part's end line and length, APU RAM against the stream, over tick
# work, late frames and regions; then the tick guard (a report, no gate);
# then a stream stopped on a header, whose tick must go on (exit 1 if not);
# then two PAL phases where the head hold must be taken (exit 1 if not).
bench-apustream: lib
	@scripts/install-luna.sh
	@python3 devtools/apustreambench/run.py sweep
	@python3 devtools/apustreambench/run.py guard
	@python3 devtools/apustreambench/run.py stop
	@python3 devtools/apustreambench/run.py hold
	@python3 devtools/apustreambench/run.py rearm
	@python3 devtools/apustreambench/run.py order

# What C costs against assembly written by hand, routine by routine, on luna
# (devtools/gapbench/README.md). `make tests` runs it with --check.
bench-gap:
	@scripts/install-luna.sh
	@python3 devtools/gapbench/run.py

# oamPlaceWorld() against its previous body (place_old.asm) on the same batches,
# SlowROM and FastROM, on luna (devtools/placebench/run.py). A report, no gate.
bench-place:
	@scripts/install-luna.sh
	@python3 devtools/placebench/run.py

# L4 S0, a count before any code: what static frames would take, under three edge
# models. Reads the comments
# QBE_SFRAME_DUMP=1 adds to the .c.asm (the ROMs do not change): build with it first.
count-sframe:
	@python3 devtools/sframe/test_sframe_count.py
	@python3 devtools/sframe/sframe_count.py --corpus examples --lib-casm lib/build/lorom

# A1 S0: the IR is kept only on request (CC65816_KEEP_IR); a report for a lot's decision, no gate
A1_IR ?= build/a1_ir
count-a1:
	@test -d $(A1_IR) || { echo "count-a1: no IR in $(A1_IR); build it first: make clean && CC65816_KEEP_IR=$(abspath $(A1_IR)) make"; exit 1; }
	@python3 devtools/sframe/a1_count.py --corpus examples --lib-casm lib/build/lorom --ir-dir $(A1_IR)

count-i1:
	@test -d $(A1_IR) || { echo "count-i1: no IR in $(A1_IR); build it first: make clean && CC65816_KEEP_IR=$(abspath $(A1_IR)) make"; exit 1; }
	@python3 devtools/sframe/i1_count.py --corpus examples --lib-casm lib/build/lorom --ir-dir $(A1_IR)

count-i1-calib:
	@test -d $(A1_IR) || { echo "count-i1-calib: no IR in $(A1_IR); build it first: make clean && CC65816_KEEP_IR=$(abspath $(A1_IR)) make"; exit 1; }
	@python3 devtools/sframe/i1_calib.py compile --qbe bin/qbe --ir-dir $(A1_IR) --out build/i1_calib
	@python3 devtools/sframe/i1_calib.py report --dir build/i1_calib

test-sframe:
	@python3 devtools/sframe/test_sframe_link.py --oracle

# DOXY_STRICT=1 (set by the docs-strict target) turns Doxygen warnings into
# errors. It is NOT the default: Doxygen resolves some directory links
# differently on Windows, so a doc warning must not be able to block a build
# on another platform (it did, on the first push of the gaps-review P7 gate,
# when `release` still depended on `docs`).
docs:
	cd docs && { cat Doxyfile; $(if $(DOXY_STRICT),echo "WARN_AS_ERROR = FAIL_ON_WARNINGS";) } | doxygen -
	@# The showcase landing page is the site's front door. The documentation
	@# hub (mainpage.md) is an ordinary page, documentation.html, with its own
	@# place in the navigation tree; Doxygen's index.html is an empty main page
	@# that the showcase replaces. (Until 2026-10-14 the hub WAS index.html,
	@# copied aside: every menu link to index.html#… then opened the showcase.)
	@# Kept in the Makefile so a local `make docs` and the CI deploy build the
	@# identical site.
	@# A file name written in the text (KNOWN_LIMITATIONS.md) is autolinked by
	@# Doxygen to that file's empty "File Reference" page: move those links to
	@# the page itself (Markdown links are rewritten earlier, by the filter).
	@python3 devtools/docs_relink.py
	@cp docs/landing/index.html docs/build/html/index.html
	@echo "========================================="
	@echo "Documentation generated in docs/build/html/"
	@echo "  index.html         -> showcase landing (docs/landing/index.html)"
	@echo "  documentation.html -> Doxygen docs hub (mainpage.md)"
	@echo "========================================="

# The P7 gate: the same build with warnings as errors, run by the doc-render
# job on Linux with the pinned Doxygen.
docs-strict: DOXY_STRICT := 1
docs-strict: docs

#------------------------------------------------------------------------------
# Release packaging
#------------------------------------------------------------------------------

release: all
	@echo ""
	@echo "=========================================="
	@echo "Creating OpenSNES SDK release package..."
	@echo "=========================================="
	@mkdir -p $(RELEASE_DIR)/opensnes
	@mkdir -p $(RELEASE_DIR)/opensnes/bin
	@mkdir -p $(RELEASE_DIR)/opensnes/lib
	@mkdir -p $(RELEASE_DIR)/opensnes/make
	@mkdir -p $(RELEASE_DIR)/opensnes/templates
	@cp -r bin/* $(RELEASE_DIR)/opensnes/bin/ 2>/dev/null || true
	@# Debug information out (2026-10-25): the tools and the toolchain are
	@# built with -g for the sanitizers and gdb, which made 72 of the 76 MB of
	@# the v0.50.0 zip's content. -S removes the debug sections only (GNU and
	@# Apple strip alike); the symbol table stays for a backtrace. On macOS
	@# clang writes the debug information beside a program it compiles and
	@# links in one step, as a <program>.dSYM folder: it goes, and strip is
	@# given the files only (a folder stops Apple's strip, 2026-10-26).
	@rm -rf $(RELEASE_DIR)/opensnes/bin/*.dSYM
	@for f in $(RELEASE_DIR)/opensnes/bin/*; do \
		[ -f "$$f" ] && { $(STRIP) -S "$$f" || exit 1; }; done; true
	@cp -r lib/include $(RELEASE_DIR)/opensnes/lib/
	@# The objects, the label index and the objects' texts: the build links
	@# lib/build/<flavour>/*.o, reads symbols.txt when a link fails, and
	@# opensnes-rom place / check read the call graph of the linked objects
	@# from X.c.asm (C, with its side table) and X-asm.text.asm (assembly)
	@# (L4 static frames, 2026-11-14). The wrappers X.asm stay out.
	@cd lib && find build \( -name '*.o' -o -name symbols.txt -o -name '*.c.asm' -o -name '*.text.asm' \) | tar -cf - -T - | tar -xf - -C $(abspath $(RELEASE_DIR))/opensnes/lib
	@cp -r make/* $(RELEASE_DIR)/opensnes/make/
	@cp -r templates/* $(RELEASE_DIR)/opensnes/templates/
	@# Starter project — extract the zip and `make` in opensnes/starter/ works
	@# with zero config (its OPENSNES default resolves to the SDK root at ..).
	@# Tracked files only: a plain `cp -r` shipped the local game.sfc and
	@# objects, so the user's first `make` linked nothing.
	@git ls-files starter | tar -cf - -T - | tar -xf - -C $(RELEASE_DIR)/opensnes
	@# Project test harness (`make test` in user projects) + the pinned-luna
	@# installer, with the pin and the archives' SHA-256 it checks (without
	@# luna.sha256 the installer refuses every archive: the zips up to v0.50.0
	@# shipped without it). Not the SDK's corpus manifest/baselines.
	@mkdir -p $(RELEASE_DIR)/opensnes/testing $(RELEASE_DIR)/opensnes/scripts
	@cp testing/luna.version testing/luna.sha256 $(RELEASE_DIR)/opensnes/testing/
	@cp scripts/install-luna.sh $(RELEASE_DIR)/opensnes/scripts/
	@# No devtools script in the zip (2026-10-06): a user build runs binaries
	@# of bin/ and the shell CLI only, and check_doc_drift.py (anchor 17)
	@# fails if make/common.mk calls an interpreter again. Its name lists
	@# (make/removed_api.txt, changed_api.txt) ship with make/.
	@# No examples and no generated HTML in the SDK zip (2026-10-05, the
	@# two-audiences rule): the examples ship once, for every OS, as
	@# opensnes-examples_<version>.zip (`make release-examples`), and the
	@# documentation is published online from `main` (deploy_docs.yml).
	@# Compressed, they were 14 MB of a 40 MB zip (v0.46.0 arm64), re-shipped
	@# four times; the static binaries of bin/ are most of what remains.
	@cp README.md $(RELEASE_DIR)/opensnes/ 2>/dev/null || true
	@cp LICENSE $(RELEASE_DIR)/opensnes/ 2>/dev/null || true
	@cp CHANGELOG.md $(RELEASE_DIR)/opensnes/ 2>/dev/null || true
	@cp ATTRIBUTION.md $(RELEASE_DIR)/opensnes/ 2>/dev/null || true
	@# GPL-2.0 §3: the wla-dx binaries (a patched fork) ship with the licence
	@# text and a pointer to their exact source (compiler/PINS.md: fork URL and
	@# commit of every toolchain submodule).
	@cp compiler/wla-dx/LICENSE $(RELEASE_DIR)/opensnes/LICENSE-wla-dx
	@cp compiler/PINS.md $(RELEASE_DIR)/opensnes/TOOLCHAIN-SOURCES.md
	@# zip -r updates an existing archive in place; start from nothing so no
	@# entry of an earlier build survives.
	@rm -f $(RELEASE_DIR)/$(RELEASE_NAME).zip
	@cd $(RELEASE_DIR) && zip -q -r $(RELEASE_NAME).zip opensnes
	@rm -rf $(RELEASE_DIR)/opensnes
	@echo ""
	@echo "=========================================="
	@echo "Release created: $(RELEASE_DIR)/$(RELEASE_NAME).zip"
	@echo "=========================================="

# The examples archive: the tracked sources and assets of every example,
# plus the ROMs built in this tree under examples/bin/. One archive per
# version, not per OS — nothing in it is platform-specific.
EXAMPLES_NAME := opensnes-examples_$(VERSION)
release-examples: examples
	@rm -rf $(RELEASE_DIR)/$(EXAMPLES_NAME) $(RELEASE_DIR)/$(EXAMPLES_NAME).zip
	@mkdir -p $(RELEASE_DIR)/$(EXAMPLES_NAME)/examples/bin
	@git ls-files examples | tar -cf - -T - | tar -xf - -C $(RELEASE_DIR)/$(EXAMPLES_NAME)
	@find examples -path "*/bin" -prune -o -name "*.sfc" -exec cp {} $(RELEASE_DIR)/$(EXAMPLES_NAME)/examples/bin/ \;
	@cp README.md LICENSE ATTRIBUTION.md $(RELEASE_DIR)/$(EXAMPLES_NAME)/
	@cd $(RELEASE_DIR) && zip -q -r $(EXAMPLES_NAME).zip $(EXAMPLES_NAME)
	@rm -rf $(RELEASE_DIR)/$(EXAMPLES_NAME)
	@echo "Examples archive: $(RELEASE_DIR)/$(EXAMPLES_NAME).zip ($$(ls examples/*/*/*.sfc examples/*/*/*/*.sfc 2>/dev/null | wc -l) ROMs)"

# Consume the release zip the way a user does: extract it, build the
# starter and a scaffolded project, run the project test when luna is here.
# CI runs it right after `make release` on every OS (opensnes_build.yml,
# release.yml).
release-smoke:
	@python3 devtools/release_smoke.py $(RELEASE_DIR)/$(RELEASE_NAME).zip

clean-release:
	-rm -rf $(RELEASE_DIR)

#------------------------------------------------------------------------------
# Help
#------------------------------------------------------------------------------

# The protocol rows that name a fixture (a ROM that asks the hardware a
# question, out of examples/): `make` does not build fixtures, so the two
# targets below build these first.
PROTOCOL_FIXTURES = $(shell grep -oE '^\| [0-9]+ \| `testing/[a-z0-9_/]+`' docs/HARDWARE_VERIFICATION.md | grep -oE 'testing/[a-z0-9_/]+')

# The ROMs of the hardware verification protocol (docs/HARDWARE_VERIFICATION.md),
# numbered in grid order, for a flash cart's SD card.
hardware-kit:
	@for d in $(PROTOCOL_FIXTURES); do $(MAKE) -s -C $$d || exit 1; done
	@sh scripts/hardware-kit.sh

# Before a console session: every protocol ROM alive from pseudo-random RAM
# (three seeds) and under PAL, every VRAM DMA byte in blank. Reads the same
# table as hardware-kit. ROWS=1-7 restricts it to the gate rows.
hardware-preflight:
	@scripts/install-luna.sh
	@for d in $(PROTOCOL_FIXTURES); do $(MAKE) -s -C $$d || exit 1; done
	@python3 testing/hardware_preflight.py $(if $(ROWS),--rows $(ROWS))

# A project's sources against the names 0.49 removed and the two calls that
# change meaning (docs/UPGRADING.md): make check-upgrade SRC=<folder>
check-upgrade:
	@test -n "$(SRC)" || { echo "usage: make check-upgrade SRC=<folder-or-file>"; exit 2; }
	@bin/opensnes upgrade $(SRC)

help:
	@echo "OpenSNES SDK Build System"
	@echo ""
	@echo "Targets:"
	@echo "  all       - Build everything (default)"
	@echo "  compiler  - Build cc65816 (cproc+QBE) and WLA-DX"
	@echo "  tools     - Build asset tools (font2snes)"
	@echo "  lib       - Build OpenSNES library"
	@echo "  examples  - Build all example ROMs"
	@echo "  tests     - Build test ROMs"
	@echo "  fixtures  - Build every ROM fixture of testing/fixtures/ (lib, compiler, stress)"
	@echo "  docs      - Generate API documentation (requires doxygen)"
	@echo "  release   - Create the SDK release zip (toolchain, tools, lib, make, templates, starter; no examples, no HTML)"
	@echo "  release-examples - Create the examples archive (sources, assets, built ROMs), one per version"
	@echo "  hardware-kit - Collect the real-console protocol ROMs (docs/HARDWARE_VERIFICATION.md)"
	@echo "  bench-sdk - The same C built by OpenSNES and by PVSnesLib, timed on luna (needs PVSNESLIB_HOME)"
	@echo "  bench-lib - The same library calls through both SDKs, timed on luna (needs PVSNESLIB_HOME)"
	@echo "  bench-twins - The examples both SDKs have, side by side on luna (needs PVSNESLIB_HOME)"
	@echo "  bench-slots - Sprites at fixed VRAM slots against the dynamic engine, on luna"
	@echo "  bench-apustream - The apustream module (HDMA to APU RAM) on a generated stream, on luna"
	@echo "  bench-gap - What C costs against hand-written assembly, twelve routines, on luna"
	@echo "  bench-place - oamPlaceWorld() against its previous body, same batches, on luna"
	@echo "  count-sframe - L4 S0: the static-frame count (every .c.asm carries the side table since S1)"
	@echo "  count-a1 - A1 S0: what the first integer argument in A would take (census from the side table, the text and the kept IR)"
	@echo "  count-i1 - I1 S0: what inlining the same-file calls would take (eligible callees, sites, ROM; same inputs as count-a1)"
	@echo "  count-i1-calib - I1 S2: the inliner's decline reasons and the size rule's calibration (kept IR recompiled with CC_TRACE_INLINE)"
	@echo "  test-sframe - L4 S1: opensnes-rom place / check --objects on the corpus, the noedge fault, the S0 count as oracle"
	@echo "  test-difftest - Random C integer expressions, compiled and run on luna, against a model of C checked by clang (SEEDS=1000-1999 to hunt)"
	@echo "  hardware-preflight - Replay those ROMs on luna from random RAM and under PAL before a console session (ROWS=1-7)"
	@echo "  check-upgrade SRC=<dir> - List the names 0.49 removed, and the calls that change meaning, in a project's sources (docs/UPGRADING.md)"
	@echo "  clean     - Clean all build artifacts"
	@echo "  clean-all - clean, plus the benchmarks' builds, the fuzz corpus, the release zips, the generated docs and the tests' temp files"
	@echo "  install   - Install binaries to bin/"
	@echo "  verify-toolchain - Check that compiler submodules match compiler/PINS.md"
	@echo "  lint-commits - Validate commit messages in origin/develop..HEAD (RANGE=... overrides)"
	@echo "  lint-docs - Check anchored doc claims (version macros, ROADMAP status, examples count)"
	@echo "  lint      - Run every lint we have (lint-docs + lint_asm + test-devtools + lint-commits)"
	@echo "  test-devtools - Unit tests of the sentinels (devtools/test_*.py) and of the luna harness"
	@echo "  hooks     - Install the commit-msg and pre-push git hooks (scripts/githooks)"
	@echo "  check-clean-export - Build every example from a clean export of HEAD, as CI does"
	@echo "  clean-tmp - Remove what the tests left in \$$OPENSNES_TMP (default /tmp/opensnes-tests); make tests ends with it"
	@echo "  test-sanitizers - Rebuild the host toolchain and tools with ASan+UBSan and run fixtures, lib, goldens, corpus (restores the normal binaries at the end)"
	@echo "  test-toolchain-suites - Run cproc / QBE / wla-dx upstream test suites on the fork binaries (known-fail ratchets in devtools/toolchain-suites/)"
	@echo "  test-link-modules - Link every lib module alone (declared deps only) and in two all-together groups"
	@echo "  test-bank-spill   - Rebuild four examples with bank $$00 full: code in bank $$01 must show the same frames"
	@echo "  fuzz      - Fuzz lodepng and the IT loader with libFuzzer for FUZZ_SECONDS each (ASan+UBSan)"
	@echo "  fuzz-replay - Replay the committed fuzz regression inputs (tools/fuzz/crashes/)"
	@echo "  help      - Show this help"
