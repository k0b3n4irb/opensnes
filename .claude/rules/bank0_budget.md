---
paths:
  - "templates/**"
  - "make/**"
  - "lib/source/**"
  - "compiler/**"
---

# Bank $00 ROM Budget (Auto-loaded)

## What is true since 2026-10-10: a full bank $00 is not a failure

Bank $00 ROM holds **code only** (C const data is in the asset banks since
#127.3), and code is not tied to it: every C function and every library
routine is a `SUPERFREE` section reached by `jsl`, function pointers carry
their bank, a `switch` compiles to compares, const tables are read far and
plain RAM through the data bank. When bank $00 is full the linker places
the next sections in bank $01 and up, and the ROM works.

The build used to refuse it. `BANK0_FAIL_THRESHOLD` (1024 from 2026-09-23)
failed the link under 1024 free bytes with "the next code section will not
fit" — a ratchet from the time a C-read const table HAD to be in bank $00.
A game built on the SDK asked where code goes next once bank $00 fills
(issue #168): to bank $01 and up, the library's routines (`vramQueueFlush`,
`oamSetSize`, `bgSetScroll`, `setMode`…) among them, and the ROM works
(`make test-bank-spill`, below).

So:

- `BANK0_FAIL_THRESHOLD` is **0 by default** (never fails). The knob stays
  for a project that wants its code bank watched.
- `opensnes-rom check` reports, at every link, the free bytes of bank $00
  and how much code the linker placed in the next banks.
- `make test-bank-spill` (in `make tests`) rebuilds four examples with bank
  $00 given no room and compares them frame for frame with the normal
  build; it fails if no code section actually left bank $00.
- What cannot move is what is **pinned** (`BANK 0`, `FORCE`): the startup
  code and the interrupt handlers of `crt0.asm`, a hand-written section
  that says so. Those failing to fit is a linker error, loud.

**Before pinning a section to bank $00, or writing library assembly:** a
routine that may be placed anywhere must not read ROM data, nor `jsr` /
`jmp` to another section, with 16-bit addressing. An audit of
`lib/source`, `lib/contrib` and `templates` on 2026-10-10 found none in a
`SUPERFREE` section. The bank-blind read guard covers the project's C; it
does not read library assembly.

Everything below is the history of the ratchet and of the asset banks. The
parts on `ASSET_SECTION`, on `-d` and on the RAM band are current; the
threshold tables are not.

## The two-step ratchet

| Stage | Check | Trigger | Outcome |
|-------|-------|---------|---------|
| 🔴 Hard fail | `static const` actually spilled to bank $01+ | spill happened at link | build fails (exit 1) |
| 🔴 Hard fail | bank $00 free space < `BANK0_FAIL_THRESHOLD` (default **16 bytes**) | imminent — one more const literal will overflow | build fails (exit 1) |
| 🟡 Soft warn | bank $00 free space < `--warn-threshold` (default 2048 bytes) | comfort margin gone | warning printed, build continues |

Implementation: `devtools/symmap/symmap.py` (`print_bank0_overflow_check`)
+ `make/common.mk` (the post-link check after every `.sfc` build).

Spill detection (since 2026-07-07) is **section-based**: the checker parses
the .sym `[sections]` block and hard-fails any `.rodata.N` section (QBE's
per-datum C const emission) placed in bank $01+, naming the contained
symbols. This covers named top-level statics, which the older
`string.N`/`name.N` symbol heuristics missed — likemario's anim clips
spilled right through the ratchet and shipped a dead animation before
this. Sections holding only `__opensnes_force_emit_*` anchors are exempt
(linker-only data, never C-deref'd).

## Default threshold: 1024 bytes (since 2026-09-23)

| State                                   | Corpus min free            | Threshold |
|-----------------------------------------|----------------------------|-----------|
| v0.16.0 (`mapscroll.sfc`)               | 28 bytes                   | 16        |
| wip/a6-a7-atomic-v3 (post-A6)           | 12 bytes                   | 8         |
| #127.3 flip (2026-09-07)                | 2168 (mode5_hires)         | 8 (kept)  |
| 2026-09-22, measured                    | **12** (continuous_scroll, likemario) | 8 |
| **2026-09-23, examples on ASSET_SECTION** | **1912** (blocks); next 5359 (likemario) | **1024** |

What happened on 2026-09-23: every data-only `superfree` section of the
examples (94 sections, 53 files) became `ASSET_SECTION`, and the six
sections forced `SEMIFREE BANK 0` (breakout, blocks, likemario) followed
once their C readers were `const`. Bank $00 went from "14 examples within
28 bytes of full" to one example under 5 KB. That one, blocks, keeps the
SNESMOD driver blob (`.sm_spc`, 5.5 KB) and its code in bank $00 by
choice — the next lever if it ever needs more.

The move also cost two link failures and one real bug, both worth
remembering: `.mul32` / `.div32` were pinned `BANK 7 FREE` and had no room
once assets filled bank 7 highest-first (now `SEMISUPERFREE BANKS 7-1` like
the assets); and the object engine read the map with a hardcoded bank $00
at thirteen sites — invisible for as long as no map had ever left bank $00
(`KNOWN_LIMITATIONS.md`, fixed the same day, pinned by the fixture whose
map is in bank $02).

The threshold is a **ratchet**: never RAISE it (= weaken the gate) unless
the current build's actual minimum dropped below it after a refactor was
tried. 1024 sits 888 bytes under blocks and leaves the 2048 soft warning to
name it at every build. Re-measure with the loop at the end of this file
before quoting any figure here.

## The link keeps only what is referenced (since 2026-10-08)

`make/common.mk` links with `wlalink -d` (`LD_DISCARD ?= 1`): a section no
kept section refers to is dropped. The library emits one section per
function, so listing a module in `LIB_MODULES` no longer costs its whole
size. A minimal ROM went from about 9.8 KB of library and startup code in
bank $00 to 2.4 KB, then to 1.9 KB on 2026-10-09 (PVSnesLib, which always
linked this way: 2.0 KB) when the mouse, Super Scope and multitap readers
stopped being called by name: the NMI handler reaches each through a
pointer that `mouseInit()` / `scopeInit()` set, so a ROM that arms no such
device does not link them (569 bytes). Across the corpus the smallest free space in bank
$00 went from 1912 bytes (blocks) to **10 675** (blocks again; then
likemario 13 048, mapandobjects 16 826), measured on the clean build of
2026-10-08. `BANK0_FAIL_THRESHOLD` stays at 1024 for now: tightening it is
the audit step described below, not a side effect of this change.

What it changes for whoever writes library code: a section reached only
through its **address** — a table of code read by offset, a blob copied by
a hard-coded label that no instruction names — is dropped unless it is
declared `KEEP`. Everything in the corpus is reached by symbol today;
`make test-link-modules` links with `LD_DISCARD := 0` so that it still sees
every cross-module reference.

Until 2026-11-30 `-d` never dropped a `SEMISUPERFREE` section: wlalink's
`discard.c` listed every status whose address it chooses but that one, so
every `ASSET_SECTION`, every C `.rodata.N` and the library's
`SEMISUPERFREE` tables and `.mul32` / `.div32` stayed in every ROM, used or
not (a user's asset of 116 KB in one real case). The wla-dx fork drops them
now (`f6f3ba7`). Measured on the clean corpus of that day: 66 examples drop
1 145 to 29 746 bytes each (`.mul32` 400, `.div32` 755 and the 53 bytes of
`rt32_nmi_save` they alone called, unused DECLARE_*_ASSET structs and the
blobs only those named, unused library const tables), and the before ROM of
every example and fixture, run 600 frames on luna, never read nor executed
a byte of a dropped section by CPU or by VRAM DMA (only the masked high byte
of a 16-bit byte load at the end of a neighbour). The link prints the
dropped sections named `asset.*` (`[LD] assets nothing refers to, left out of
the ROM: …`, from `wlalink -v1`); a dropped C const or a hand-written section
of another name gets no line. `ASSET_SECTION_KEEP` (or `KEEP` on a
`.SECTION` line) keeps one read by address only. `_sizeof_label` and
`:label` keep the section of `label`.

## Keeping assets out of bank $00 in the first place (since 2026-07-22)

Most bank-$00 pressure is not code — it is payload that never needed to
be there. `.SECTION … SUPERFREE` lets the linker choose, and it chooses
the first bank that fits, which is bank $00. `examples/games/rpg` sat at
**12 free bytes** with 12 KB of map data parked in the code bank.

Assets do not need bank $00:

- anything handed to a lib DMA function (tiles, tilemaps, palettes,
  fonts) travels as a **far pointer** — `dmaCopyVram` and friends read
  the bank byte;
- anything C reads through a **`const`** pointer is a far read (#121).

Only const data that C dereferences through a *non*-const pointer must
stay. So declare payload with the macro from `templates/assets.inc`,
included automatically in every assembled file:

```asm
ASSET_SECTION "townmap"
town_map:    .incbin "res/town_map.bin"
.ENDS
```

You do not pick a bank. The macro uses `SEMISUPERFREE BANKS 7-1`, so the
linker tries the highest bank first and walks down; bank $00 is simply
not a candidate. The RPG went from 12 to **9393** free bytes in bank $00
this way, with a pixel-identical ROM.

The range is a *string* define: `BANKS ASSET_BANKS` with
`.DEFINE ASSET_BANKS "7-1"` is substituted as text and works (that is what
`assets.inc` has always done); a numeric expression there is what wlalink
rejects ("malformed BANKS list"). Since 2026-09-24 the string comes from
make (`-D 'ASSET_BANKS_VAL="N-1"'`, N = `ROM_BANKS` − 1) so a 32-bank ROM
puts assets in banks 31 down to 1; the prebuilt library's own asm sections
keep the literal "7-1", which exists in every memory map the SDK ships.

Every link now also prints how much declared payload ended up in bank
$00 (`report_bank0_asset_payload` in `symmap.py`). It matches section
names exactly — `.rodata*` from QBE and `asset.*` from the macro —
because an earlier heuristic version flagged `.text.bgSetMapPtr` for
containing "map", and a report you cannot trust is worse than none.
Sections that opt out of the macro are simply not counted.

### The default since #127.3 (2026-09-07)

QBE now emits every C const datum as `.SECTION ".rodata.N" SEMISUPERFREE
BANKS ASSET_BANKS` — the same directive as `ASSET_SECTION`, applied by
the compiler. Nothing to opt into: `static const` tables, string
literals and initialised const structs land in the asset banks (highest
first) and bank $00 keeps code. What made it safe: every C read of const
data is a far read (#121), every lib call carries a far pointer (A6), and
`devtools/check_bank_reads.py` fails the link on any symbol in bank $01+
read with bank-$00 addressing (0 hits across the corpus at the flip).
The old `.rodata`-in-bank-$01+ and `string.N` spill heuristics in
`symmap.py` are retired — that placement is the intent now.

HiROM, which broke in the 2026-07 experiment, needed two things: `.BASE
$C0` on every HiROM unit (`memmap_hirom.inc`, `hdr_hirom.asm`) so a label
at offset $0000 of linker bank *n* is addressed at `$Cn:0000` — the only
mapping of that half — and a wlalink patch so `.BASE` does not leak into
RAMSECTION labels (`$7E` + `$C0` was out of 24-bit range; `$7E` + `$80`
under FastROM silently gave `$FE`). `compiler/wla-dx` therefore carries
**1 local patch** (`opensnes/ram-labels-ignore-base`, see
`compiler/PINS.md`). `symmap.py` and `check_bank_reads.py` fold the
`$C0`/`$80` window back to the linker bank when they read a `.sym`.

Corpus effect at the flip: the bank-$00 minimum went from **12 bytes**
(blocks, likemario, mapandobjects) to **2168** (mode5_hires); the 2026-07
note's "honest ceiling" — hand-written asm payload such as blocks's
`data.asm` strings or snesmod's driver — is what remains in bank $00 by
choice.

**(Superseded 2026-09-23 — see the table at the top: the examples moved to
`ASSET_SECTION` and the threshold went to 1024. Kept as history.)**
**Measured again 2026-09-22: the minimum is back to 12 bytes**
(`continuous_scroll`, `likemario`; then a plateau of 28 across six more).
Code growth since the flip ate the headroom it bought, so the margin above
`BANK0_FAIL_THRESHOLD = 8` is **4 bytes** on two examples. Tightening the
threshold is therefore NOT currently possible — the audit step below has to
start by refactoring those two. Re-measure with the loop at the end of this
file before quoting any figure here; this one has now been stale twice.

## When to bump `BANK0_FAIL_THRESHOLD` tighter

Bumping the default tighter (say 64 → 128 → 256) is a **deliberate audit
step**, not an incremental commit. Procedure:

1. Run `make` and list every example with `(N bytes free)` warnings under
   the new threshold.
2. For each, refactor: combine related const arrays into a single array
   with offset macros (the canonical pattern, see
   `KNOWN_LIMITATIONS.md:68-72`); move large data to RAM (drop the
   `const`); or use assembly with explicit bank addressing.
3. Validate the refactor with `make clean && make` + the full
   `--quick` test suite — heavy const moves can shift VRAM/WRAM
   addresses.
4. Bump `BANK0_FAIL_THRESHOLD` in `make/common.mk` *and* this file in
   the same commit.

## When to bump it looser

Almost never. If a chantier needs more headroom on a specific example,
override per-example via the example's Makefile:

```makefile
BANK0_FAIL_THRESHOLD := 0   # disabled for this build only
```

…or pass `make BANK0_FAIL_THRESHOLD=0`. This is for short-term debugging
only — the chantier should refactor const data before merging.

## Per-example breakdown (run today)

```sh
for sym in $(find examples -name '*.sym'); do
    free=$(python3 devtools/symmap/symmap.py --check-bank0-overflow "$sym" \
           2>&1 | grep -oE '\(([0-9]+) bytes free' | head -1 | grep -oE '[0-9]+')
    [ -n "$free" ] && echo "$free $sym"
done | sort -n
```

Read the bottom of the list. Anything below 100 bytes is a candidate for
the next refactor wave.

## The RAM twin: C RAM band budget (since 2026-07-11)

The same silent-failure family exists for RAM: **plain** C-accessible RAM
must sit in `$00:0000-$1FFF` (the 8 KB WRAM mirror) — anything higher is
silently wrong-banked by the compiler's `sta.l $0000,x` addressing. Since
chantier B2 (2026-09) the escape is `FAR` (`snes/types.h`): the object
goes to `$7E:2000-$FFFF` with bank-honouring codegen, and the link prints
that band too (`OK: far RAM band $7E:2000-$FFFF: N bytes free …`, no
threshold yet). When a plain-band warning names a bulk buffer (tilemap,
palette, HDMA table, entity pool), the refactor is one `FAR` — see
`docs/tutorials/far_ram.md` and the breakout migration (1436 → 6880 bytes
free). `make/common.mk` runs
`symmap.py --check-ram-budget` after every link:

| Stage | Trigger | Outcome |
|-------|---------|---------|
| 🔴 Hard fail | a bank-$00 RAM section crosses or sits past `$2000` | build fails (exit 1) |
| 🔴 Hard fail | free space < `RAM_FAIL_THRESHOLD` (default **512 bytes**) | build fails (exit 1) |
| 🟡 Soft warn | free space < `RAM_WARN_THRESHOLD` (default **1024**) | warning + largest-sections list, build continues |

The free-byte count prints at every link — this is the *instrument* that
turns "will the game hit the 8 KB RAM ceiling?" into a tracked number
(the decision gate for scheduling the B2 chantier). Corpus baseline at
introduction: breakout 668 bytes free, blocks 928 — warnings on those
two are deliberate, they really are within 1 KB of the ceiling.
`SKIP_RAM_CHECK=1` bypasses; the same ratchet discipline applies (never
raise the fail threshold above the corpus minimum without a refactor).

## Why this rule exists

A 1-day external review on 2026-05-07 flagged that 12 examples were
within 71 bytes of bank $00 ROM overflow with the existing 2 KB warn
threshold. The hard-fail path existed for actual spills but **not for
imminent ones**. Ratchet added in the same review session.

## When this rule does NOT apply

- Examples that don't link C code (assembly-only ROMs are not subject
  to the const-spill class).
- SuperFX `.sfx.bin` builds (GSU is its own ROM space, separate from
  the 65816 bank $00).
- Debug-mode builds explicitly using `SKIP_BANK0_CHECK=1` (which already
  bypasses the entire check). If you set it, document why in the commit.

## Cross-references

- `KNOWN_LIMITATIONS.md` (bank $00 ROM overflow entry, severity 🟢)
- `make/common.mk` (the wiring)
- `devtools/symmap/symmap.py` (the check)
- `.github/workflows/opensnes_build.yml` (the CI gate)
