#!/usr/bin/env bash
# Print the C/C++ files this change touches: committed since BASE (default: merge-base with
# main-lab, legacy fork-drift, else the parent commit), staged, unstaged and untracked. Vendored/generated code is skipped.
set -uo pipefail
cd "$(git rev-parse --show-toplevel)"
BASE="${1:-$(git merge-base HEAD main-lab 2>/dev/null || git merge-base HEAD fork-drift 2>/dev/null || git rev-parse -q --verify HEAD~1 2>/dev/null || git rev-parse HEAD)}"
{
  git diff --name-only --diff-filter=ACM "$BASE" -- '*.c' '*.cpp' '*.h' '*.hpp'
  git ls-files --others --exclude-standard -- '*.c' '*.cpp' '*.h' '*.hpp'
} | sort -u | grep -vE '^(lib/EpdFont/builtinFonts/|lib/Epub/Epub/hyphenation/generated/|lib/third_party/|lib/miniz/third_party/|lib/Lua/|test/doctest/|test/fixtures/)' || true
