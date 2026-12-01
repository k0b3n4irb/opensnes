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

- The dynamic sprite engine: no VBlank budget in its NMI hook, no bound on its
  sixteen 32x32 slots (`KNOWN_LIMITATIONS.md`, `silent_defects_log.md`). A fix
  is a lot of its own, Class B.
- `examples/color/hicolor_1792`: its clean HTIME window is open until measured
  on a console; luna's per-byte CGRAM gate is not in the pinned version.
- A11 of `STRUCTURAL_DEFECTS.md`: the backend never indexes with Y.

## Not mine to decide

- Whether `.claude/notes` stays tracked in the public repository (asked to the
  owner on 2026-12-01).

## Where the rest is

- What concerns the private game and the open lots: `.claude/notes/private/`.
- Compiler chantier notes: `chantiers/c_asm_gap_plan.md`, `chantiers/gap_lots/`.
