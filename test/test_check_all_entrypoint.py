"""scripts/check_all.sh is the single local entry point: it must run every lint CI runs."""

import re
from pathlib import Path

ROOT = Path(__file__).parents[1]
# Lints that need a firmware build artifact; they run after `pio run`, not offline.
NEEDS_FIRMWARE_BUILD = {"scripts/check_flash_headroom.py"}


def test_check_all_covers_every_ci_lint_script():
    ci = (ROOT / ".github" / "workflows" / "ci.yml").read_text()
    entry = (ROOT / "scripts" / "check_all.sh").read_text()
    ci_lints = set(re.findall(r"scripts/check_[\w]+\.(?:py|sh)", ci)) - NEEDS_FIRMWARE_BUILD
    assert ci_lints, "expected CI to run at least one scripts/check_* lint"
    missing = sorted(s for s in ci_lints if s not in entry)
    assert not missing, f"scripts/check_all.sh does not run: {missing}"
