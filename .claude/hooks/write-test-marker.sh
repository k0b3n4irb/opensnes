#!/usr/bin/env bash
# Writes the "tests passed" marker of a working tree: the commit gate
# (pre-commit-check.sh) reads it.
#
# Run by the `tests` make target as its last step, so the marker follows the
# result of the run itself, in the foreground or in the background. Until
# 2026-12-04 this was a PostToolUse hook that looked for the success banner in
# a tool's output: a command that merely displayed the hooks left a marker,
# and a green run in the background never did.
#
# Usage: write-test-marker.sh [directory of the tree] (default: $PWD)

. "$(dirname "$0")/tree-key.sh" && tests_marker "${1:-$PWD}" \
    && echo "$(date '+%H:%M:%S') tests passed" >> "$MARKER"
