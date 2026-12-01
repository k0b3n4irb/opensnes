# Where the work stands (resume note, 2026-12-01)

The note a new conversation starts from. Keep it short and current: what is
open, the next step, what waits for whom. History is in the git log, the
CHANGELOG and, for older states, this file's history.

## State

- Released: v0.56.0 (`main` at `079994ea`). Work since then is on `develop`
  under `[Unreleased]` in the CHANGELOG. A release is the owner's decision.
- luna pin: `testing/luna.version`.
- The compiler campaign G1 is closed (owner, 2026-11-21) and its idiom passes
  removed.

## Open, nothing fixed

- `examples/color/hicolor_1792`: its clean HTIME window is open until measured
  on a console; luna's per-byte CGRAM gate is not in the pinned version.
- A11 of `STRUCTURAL_DEFECTS.md`: the backend never indexes with Y.

## Done since

- The dynamic sprite engine's two defects (no VBlank budget, unchecked slots)
  are fixed: `.claude/notes/tech/dynamic_sprite_budget.md` (prediction, bench
  before and after, fixture `stress/dyn_budget`). Still open there: the large
  size bit of small sprites under `OBJ_SIZE16_L64` / `OBJ_SIZE32_L64`
  (`silent_defects_log.md`, read in the code, not run).

## Not mine to decide

- Whether `.claude/notes` stays tracked in the public repository (asked to the
  owner on 2026-12-01).

## Where the rest is

- What concerns the private game and the open lots: `.claude/notes/private/`.
- Compiler chantier notes: `chantiers/c_asm_gap_plan.md`, `chantiers/gap_lots/`.
