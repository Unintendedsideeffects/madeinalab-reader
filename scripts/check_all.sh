#!/usr/bin/env bash
# Single local entry point for the repo's offline gates.
#
#   scripts/check_all.sh          fast lints (seconds): run before every commit
#   scripts/check_all.sh --full   + vulture + cppcheck + pytest + host C++ unit tests (minutes)
#
# Firmware builds are separate (scripts/pio-locked.sh run -e default): they need
# the PlatformIO toolchain and must never run concurrently with another build.
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

FULL=0
[[ "${1:-}" == "--full" ]] && FULL=1

failed=()
run() {
  local name="$1"; shift
  printf '==> %s\n' "$name"
  if ! "$@"; then failed+=("$name"); fi
}

run "firmware rules (ratchet)" python3 scripts/check_firmware_rules.py --against "$(git merge-base HEAD main-lab 2>/dev/null || git merge-base HEAD fork-drift 2>/dev/null || git rev-parse -q --verify HEAD~1 2>/dev/null || echo HEAD)"
run "agent docs" python3 scripts/check_agent_docs.py
run "hardware patterns" python3 scripts/check_hardware_patterns.py
run "feature key sync" python3 scripts/check_feature_key_sync.py
run "feature artifacts" python3 scripts/generate_feature_artifacts.py --check
run "feature boundaries" bash scripts/check_feature_boundaries.sh "$(git merge-base HEAD main-lab 2>/dev/null || git merge-base HEAD fork-drift 2>/dev/null || git rev-parse HEAD~1)"

if command -v uv >/dev/null 2>&1; then
  run "clang-format (changed files)" bash -c \
    'bash scripts/list_changed_cpp.sh | xargs -r uv run clang-format -style=file --dry-run -Werror'
fi

if [[ $FULL -eq 1 ]]; then
  run "unused python (vulture)" uv run vulture scripts
  run "static analysis (cppcheck)" bash scripts/pio-locked.sh check -e default --fail-on-defect low --fail-on-defect medium --fail-on-defect high
  run "pytest" uv run pytest -q -p no:cacheprovider
  run "host unit tests" bash test/run_host_tests.sh
fi

if ((${#failed[@]})); then
  printf '\nFAILED: %s\n' "${failed[@]}"
  exit 1
fi
printf '\nall gates passed\n'
