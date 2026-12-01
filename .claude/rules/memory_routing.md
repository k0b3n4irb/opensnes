---
paths:
  - ".claude/**"
---

# Memory routing

Project knowledge goes to `.claude/notes/`, not to the per-user `~/.claude/projects/.../memory/` (lost on a machine move). The user memory keeps only personal cross-project preferences. When in doubt, the notes.

## Where the notes are (owner decision, 2026-12-01)

`.claude/notes` is NOT in this public repository: it is a link, ignored by git, to a separate private repository on the maintainer's machine. Consequences:
- a note is committed in that repository (`git -C .claude/notes …`), never here (`lint-docs` refuses a tracked file under `.claude/notes/` and a citation of one outside `.claude/` and `CLAUDE.md`);
- a fresh clone and a worktree have no notes: a sub-agent is given the absolute path of what it must read or write;
- checking out a commit older than the move replaces the link with the old files; coming back, remove what is left and make the link again;
- what a contributor needs is written in the code, a comment, a rule or the user documentation, not only in a note.

| Type | Folder |
|---|---|
| lessons about how the project works | `notes/conventions/` |
| active multi-day chantier | `notes/chantiers/` |
| reusable workflow | `notes/patterns/` |
| technical reference or analysis | `notes/tech/` |
| current state of a moving target | `notes/status/` |
| fixed bugs kept for context | `notes/archive/` |
| structured reviews, dated | `notes/reviews/` |
| reports to and from luna and rag-partner | `notes/partners/<partner>/` (`partners.md`) |
| what concerns a game alone | `notes/private/` (ignored by the notes repository too, never committed) |

Rules that must trigger on their own are `.claude/rules/`; notes record context, rules enforce behaviour. Generated artifacts (build logs, ROM dumps) are transient and go nowhere. Layout: `.claude/notes/README.md`.

Text that moves from a note into this repository (a commit message, a comment, a rule) follows the showcase: no private project name (a partner port, the conductor, the porting kit, the Amiga oracle, the rag-partner are the neutral names). The pre-push hook refuses the private words.
