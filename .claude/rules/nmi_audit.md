---
paths:
  - "templates/crt0.asm"
  - "templates/**/*"
  - "lib/source/*.asm"
---

# NMI/VBlank Audit Rules

CRITICAL: Consult this file before ANY change to crt0.asm or NMI-related code.

## NMI Execution Order

The NMI handler runs at VBlank (~60Hz) in this exact order:

1. **OAM DMA** — VBlank-critical (VRAM write)
2. **Tilemap DMA** — VBlank-critical (VRAM write)
3. **BG scroll sync** — VBlank-critical (PPU register write)
4. **User callback** — not VBlank-critical
5. **Joypad read** — not VBlank-critical ($4218/$421A readable anytime)
6. **Mouse read** — not VBlank-critical ($4016/$4017 serial)
7. **Super Scope** — not VBlank-critical (PPU latch + $421A)

Steps 1-3 MUST complete before VBlank ends (~4KB DMA budget). Do NOT reorder them.

Steps 6 and 7 (and the multitap scan of step 5) are reached through
pointers — `mouse_reader`, `scope_reader`, `mplay5_reader` (since 2026-10-09)
— so that a ROM which arms no such device does not link its reader. Each
pointer is read only while its flag (`mouse_con`, `scope_con`,
`snes_mplay5`) is set: whatever sets a flag sets the pointer FIRST.

## Handshake Protocol

```
Main thread: sets vblank_flag=1 via WaitForVBlank ("I'm ready")
NMI handler: checks flag → if 0 = lag frame (skip work), if 1 = do work
NMI handler: clears flag=0 when done ("acknowledged")
Main thread: wakes from WAI, sees flag=0, proceeds
```

If the NMI lands between the main thread's `sta vblank_flag` and its `wai`, the
handler (`crt0.asm`, right after its pushes) sees that the interrupted address is
`vblank_wai` and returns past the `wai`: otherwise the `wai` would sleep to the next
NMI, a lost frame (`testing/fixtures/stress/wait_race`). Anything added before that
test in `NmiHandler` must keep the frame layout it reads (`11,s` PC, `13,s` PBR).

The main thread may also raise the flag without sleeping: `vblankArm()`, slices of
work while `vblankPassed()` is false, then `vblankWaitArmed()`, a busy loop on the
flag, no `wai` (`snes/system.h`; `testing/fixtures/stress/vblank_armed`). The NMI
then interrupts arbitrary main-thread code with the flag at 1: the VBlank work and
the `nmiSet()` callback run, the `vblank_wai` test does not match. A change that
lets the handler's work depend on the main thread being parked in `WaitForVBlank`
breaks that form.

Lag frames increment `frame_count` but skip VRAM work. This is intentional.

## WRAM Data Port — CRITICAL

**$2180-$2183 is NOT safe in NMI code.**

Main-thread code writes multi-byte sequences to $2180 with address set via $2181-$2183.
If NMI fires mid-sequence and touches $2180-$2183, the address/data will be **corrupted silently** when the main thread resumes.

### Static lint (chantier E1, 2026-05-09)

`devtools/check_nmi_wram_race.py` builds the call graph from each
example's `*.c.asm` intermediates (`combined.asm` is no longer
produced; until 2026-09-26 the build only ran the lint when that file
existed, i.e. never on a fresh tree), identifies the
NMI closure (NmiHandler + DefaultNmiCallback + every function passed
to `nmiSet` or, since 2026-10-25, `nmiSetLag`), and **fails the build** if any reachable
function writes to `$2180-$2183`.

Wired into `make/common.mk` post-link, runs after every example
build. Bypass per-build with `SKIP_NMI_RACE_CHECK=1` (debug-only —
document in the commit). Lib + crt0 are *not* followed; they are
audited under this checklist. The lint targets user code in NMI
callbacks, where the actual risk lives.

Regression tests: `python3 devtools/test_check_nmi_wram_race.py`.

## DP Isolation

NMI uses `tcc__nmi_registers` (page-aligned, != 0) as its direct page.
All dp-relative accesses in NMI callback C code hit NMI registers, NOT main thread registers. No save/restore needed — saves 260 cycles.

The page is 168 bytes (since 2026-11-13; 160 from 2026-10-09, 48 before) and must cover everything
the compiler addresses relative to the direct page: `.registers` ($00-$33) and
`tcc__lf` ($80-$A7), the frame of leaf C functions. A leaf called from the NMI
callback keeps its temporaries at `tcc__lf` relative to this page; if the page
stopped covering it, that frame would land on whatever RAM follows. Fixture
`testing/fixtures/compiler/leaf_frame` runs the same leaf on both pages.

## Audit Checklist (before modifying NMI)

- [ ] VBlank-critical steps (OAM, tilemap, scroll) remain first
- [ ] DMA budget stays within ~4KB per frame
- [ ] No WRAM data port ($2180-$2183) access in NMI path
- [ ] Handshake protocol (vblank_flag) unchanged
- [ ] DP isolation preserved (tcc__nmi_registers, 168 bytes: `.registers` and `tcc__lf`)
- [ ] FASTROM variant (jml.l FastNmi) updated if applicable
- [ ] Every example still passes visual regression (run the full `--quick` suite — counts drift; the gate is "all green", not a hard-coded number)
