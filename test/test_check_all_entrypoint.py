"""scripts/check_all.sh is the single local entry point: it must run every lint CI runs."""

import re
import shlex
from pathlib import Path

ROOT = Path(__file__).parents[1]
# Lints that need a firmware build artifact; they run after `pio run`, not offline.
NEEDS_FIRMWARE_BUILD = {"scripts/check_flash_headroom.py"}
SHELL_SEPS = {"&&", "||", "|", ";"}


def _split_check_all(entry: str) -> tuple[str, str]:
    m = re.search(r"if \[\[ \$FULL -eq 1 \]\]; then\n(.*?)\nfi\b", entry, re.DOTALL)
    assert m, "expected `if [[ $FULL -eq 1 ]]; then ... fi` block in scripts/check_all.sh"
    return entry[: m.start()] + entry[m.end() :], m.group(1)


def _command_lines(text: str) -> list[list[str]]:
    commands: list[list[str]] = []
    for raw in text.splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("run:"):
            line = line[4:].strip()
            if not line or line in ("|", ">", "|-", ">-"):
                continue
        try:
            tokens = shlex.split(line)
        except ValueError:
            continue
        if not tokens or tokens[0] == "-" or tokens[0].endswith(":"):
            continue
        if tokens[0] == "run" and len(tokens) >= 3:
            tokens = tokens[2:]
        commands.append(tokens)
    return commands


def _trim_sep(args: list[str]) -> list[str]:
    out: list[str] = []
    for tok in args:
        if tok in SHELL_SEPS:
            break
        out.append(tok)
    return out


def _vulture_targets(text: str) -> set[tuple[str, ...]]:
    targets: set[tuple[str, ...]] = set()
    for tokens in _command_lines(text):
        rest: list[str] | None = None
        if tokens[:3] == ["uv", "run", "vulture"]:
            rest = tokens[3:]
        elif tokens[:1] == ["vulture"]:
            rest = tokens[1:]
        elif len(tokens) >= 3 and tokens[0] in ("python", "python3") and tokens[1:3] == ["-m", "vulture"]:
            rest = tokens[3:]
        if rest is not None:
            pos = tuple(t for t in _trim_sep(rest) if not t.startswith("-"))
            if pos:
                targets.add(pos)
    return targets


def _pio_checks(text: str, *, require_locked: bool = False) -> set[tuple[frozenset[str], frozenset[str]]]:
    checks: set[tuple[frozenset[str], frozenset[str]]] = set()
    for tokens in _command_lines(text):
        rest: list[str] | None = None
        if tokens[:3] == ["bash", "scripts/pio-locked.sh", "check"]:
            rest = tokens[3:]
        elif tokens[:2] == ["scripts/pio-locked.sh", "check"]:
            rest = tokens[2:]
        elif not require_locked and tokens[:4] == ["uv", "run", "pio", "check"]:
            rest = tokens[4:]
        elif not require_locked and tokens[:2] == ["pio", "check"]:
            rest = tokens[2:]
        if rest is None:
            continue
        envs: set[str] = set()
        defects: set[str] = set()
        it = iter(_trim_sep(rest))
        for tok in it:
            if tok in ("-e", "--environment"):
                envs.add(next(it, ""))
            elif tok.startswith("--environment="):
                envs.add(tok.split("=", 1)[1])
            elif tok.startswith("-e") and len(tok) > 2:
                envs.add(tok[2:].lstrip("="))
            elif tok == "--fail-on-defect":
                defects.add(next(it, ""))
            elif tok.startswith("--fail-on-defect="):
                defects.add(tok.split("=", 1)[1])
        checks.add((frozenset(envs), frozenset(defects)))
    return checks


def test_check_all_covers_every_ci_lint_script():
    ci = (ROOT / ".github" / "workflows" / "ci.yml").read_text()
    entry = (ROOT / "scripts" / "check_all.sh").read_text()
    ci_lints = set(re.findall(r"scripts/check_[\w]+\.(?:py|sh)", ci)) - NEEDS_FIRMWARE_BUILD
    assert ci_lints, "expected CI to run at least one scripts/check_* lint"
    missing = sorted(s for s in ci_lints if s not in entry)
    assert not missing, f"scripts/check_all.sh does not run: {missing}"


def test_check_all_full_covers_ci_vulture():
    ci = (ROOT / ".github" / "workflows" / "ci.yml").read_text()
    fast, full = _split_check_all((ROOT / "scripts" / "check_all.sh").read_text())
    ci_targets = _vulture_targets(ci)
    assert ci_targets, "expected CI to run vulture"
    full_targets = _vulture_targets(full)
    assert ci_targets <= full_targets, (
        f"scripts/check_all.sh --full missing CI vulture target(s): {sorted(ci_targets - full_targets)}"
    )
    assert not _vulture_targets(fast), "vulture must run under --full, not default fast mode"


def test_check_all_full_covers_ci_pio_check():
    ci = (ROOT / ".github" / "workflows" / "ci.yml").read_text()
    fast, full = _split_check_all((ROOT / "scripts" / "check_all.sh").read_text())
    ci_checks = _pio_checks(ci)
    assert ci_checks, "expected CI to run pio check"
    full_checks = _pio_checks(full, require_locked=True)
    missing = [(sorted(envs), sorted(defects)) for envs, defects in ci_checks - full_checks]
    assert not missing, f"scripts/check_all.sh --full missing CI pio check(s): {missing}"
    assert not _pio_checks(fast), "pio check must run under --full, not default fast mode"
