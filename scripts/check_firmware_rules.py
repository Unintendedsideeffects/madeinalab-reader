#!/usr/bin/env python3
"""Ratcheting lint for the firmware coding rules that used to live only as prose.

Each rule below was a sentence in CLAUDE.md / .claude/skills. Most of them have
pre-existing violations in the tree, so the check is a *ratchet*: the per-file
violation counts recorded in ``scripts/firmware_rules_baseline.json`` may go
down but never up, and a file absent from the baseline must be clean.

  python3 scripts/check_firmware_rules.py                 # check (CI, pre-commit)
  python3 scripts/check_firmware_rules.py --write-baseline # after *removing* violations

Writing the baseline to *raise* a count is a deliberate, reviewable act: the
diff to the JSON file shows up in the PR next to the code that needed it.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BASELINE_NAME = "scripts/firmware_rules_baseline.json"

SOURCE_SUFFIXES = (".c", ".cpp", ".h", ".hpp")
SCAN_DIRS = ("src", "lib")
# Vendored or generated code: not ours to restyle.
EXCLUDED_PREFIXES = (
    "lib/third_party/",
    "lib/miniz/",
    "lib/Lua/",
    "lib/EpdFont/builtinFonts/",
    "lib/Epub/Epub/hyphenation/generated/",
    "lib/MiniBidi/minibidi",
)
EXCLUDED_SUFFIXES = (".generated.h",)

# Paths that must never be tracked in git (build outputs / personal config).
FORBIDDEN_TRACKED = (
    re.compile(r"(^|/)platformio\.local\.ini$"),
    re.compile(r"(^|/)compile_commands\.json$"),
    re.compile(r"\.generated\.h$"),
    re.compile(r"^lib/I18n/I18nStrings\.cpp$"),
    re.compile(r"(^|/)\.pio/"),
)


@dataclass(frozen=True)
class Rule:
    rule_id: str
    pattern: re.Pattern[str]
    why: str
    include: tuple[str, ...] = SCAN_DIRS
    exclude: tuple[str, ...] = ()
    keep_strings: bool = False  # match against code with string literals intact
    per_file: bool = False  # whole-file rule: pattern must be PRESENT, violation = 1

    def applies_to(self, rel: str) -> bool:
        if not any(rel == p or rel.startswith(p.rstrip("/") + "/") for p in self.include):
            return False
        return not any(rel == p or rel.startswith(p) for p in self.exclude)


RULES: tuple[Rule, ...] = (
    Rule(
        "bare-new",
        # `new T` / `new T[n]`; `new (std::nothrow) T` and placement `new (buf) T` start with '('.
        re.compile(r"(?<![\w.>:])new\s+(?!\()[A-Za-z_:]"),
        "bare `new` calls abort() on OOM under -fno-exceptions; use makeUniqueNoThrow<T>() "
        "(lib/Memory/Memory.h) or `new (std::nothrow)` with a null check",
    ),
    Rule(
        "sdk-bypass",
        re.compile(r"\b(FsFile|SdFat|SdSpiCard|FsBaseFile|SDCardManager|EInkDisplay|InputManager)\b"),
        "SdFat is not thread-safe and the SDK classes sit below the HAL; use Storage/HalFile, "
        "HalDisplay, HalGPIO (add a HAL method if one is missing)",
        exclude=("lib/hal/",),
    ),
    Rule(
        "raw-button-index",
        re.compile(r"\bHalGPIO::BTN_\w+"),
        "raw button indices ignore user remapping and orientation; use MappedInputManager::Button",
        exclude=("lib/hal/", "src/MappedInputManager.", "src/activities/settings/ButtonRemapActivity."),
    ),
    Rule(
        "shared-ptr",
        re.compile(r"\bstd::shared_ptr\b"),
        "std::shared_ptr adds an atomic refcount + control block; prefer std::unique_ptr",
    ),
    Rule(
        "std-function-in-lib",
        re.compile(r"\bstd::function\b"),
        "std::function heap-allocates its closure and costs ~2-4KB flash per signature; "
        "use a function pointer + void* context",
        include=("lib",),
    ),
    Rule(
        "hardcoded-screen-dims",
        re.compile(r"\b(800|480)\b"),
        "screen size depends on orientation; use renderer.getScreenWidth()/getScreenHeight()",
        include=("src/activities", "src/components"),
    ),
    Rule(
        "ui-string-literal",
        re.compile(r"\bdraw(?:Centered)?Text\s*\([^;]*\"[^\"]*[A-Za-z]{2}"),
        "user-facing text must go through tr(STR_*) (add the key to lib/I18n/translations/english.yaml)",
        include=("src",),
        keep_strings=True,
    ),
    Rule(
        "unaligned-cast",
        re.compile(r"reinterpret_cast<\s*(const\s+)?(u?int(16|32|64)_t|float|double)\s*\*\s*>"),
        "RISC-V faults on unaligned multi-byte loads; memcpy into a local instead of casting a byte buffer",
    ),
    Rule(
        "static-const-table",
        re.compile(r"^\s*static\s+const\s+(?!expr\b)[^=(;]*\[[^\]]*\]\s*="),
        "lookup tables should be `static constexpr` (guaranteed flash placement, compile-time init)",
    ),
    Rule(
        "arduino-macro-identifier",
        # Arduino's Print.h does `#define HEX 16` (also DEC/OCT/BIN). A variable of that name compiles
        # on the host (no Arduino headers) and fails on the device build with "invalid types 'int[int]'".
        re.compile(
            r"\b(?:char|int|unsigned|auto|bool|size_t|u?int\d+_t|const|constexpr)\b[\s*&]*(?:const\s+)?(?:HEX|DEC|OCT|BIN)\b\s*(?:\[|=|;|\{)"
        ),
        "HEX/DEC/OCT/BIN are Arduino macros (Print.h); a variable with that name only fails on the "
        "device build. Name it e.g. kHexDigits",
    ),
    Rule(
        "pragma-once",
        re.compile(r"^\s*#\s*pragma\s+once\b", re.MULTILINE),
        "headers use #pragma once",
        per_file=True,
    ),
)

_TOKEN = re.compile(
    r'//[^\n]*|/\*.*?\*/|R"([^(\s]*)\(.*?\)\1"|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'',
    re.DOTALL,
)


def strip_source(text: str, keep_strings: bool) -> str:
    """Blank out comments (and optionally string/char literals), preserving line breaks."""

    def repl(m: re.Match[str]) -> str:
        tok = m.group(0)
        if keep_strings and not tok.startswith(("//", "/*")):
            return tok
        if tok.startswith(('"', "R\"")):
            return '""' + "\n" * tok.count("\n")
        if tok.startswith("'"):
            return "' '"
        return " " + "\n" * tok.count("\n")

    return _TOKEN.sub(repl, text)


def iter_sources(root: Path):
    for top in SCAN_DIRS:
        base = root / top
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if path.suffix not in SOURCE_SUFFIXES or not path.is_file():
                continue
            rel = path.relative_to(root).as_posix()
            if rel.startswith(EXCLUDED_PREFIXES) or rel.endswith(EXCLUDED_SUFFIXES):
                continue
            yield rel, path


@dataclass
class Hit:
    rule_id: str
    rel: str
    line: int
    text: str


@dataclass
class Scan:
    counts: dict[str, dict[str, int]] = field(default_factory=dict)
    hits: list[Hit] = field(default_factory=list)


def scan(root: Path) -> Scan:
    result = Scan()
    for rel, path in iter_sources(root):
        raw = path.read_text(encoding="utf-8", errors="replace")
        variants = {False: strip_source(raw, False), True: strip_source(raw, True)}
        raw_lines = raw.split("\n")
        for rule in RULES:
            if not rule.applies_to(rel):
                continue
            code = variants[rule.keep_strings]
            if rule.per_file:
                if path.suffix in (".h", ".hpp") and not rule.pattern.search(code):
                    result.counts.setdefault(rule.rule_id, {})[rel] = 1
                    result.hits.append(Hit(rule.rule_id, rel, 1, raw_lines[0] if raw_lines else ""))
                continue
            n = 0
            for i, line in enumerate(code.split("\n"), 1):
                for _ in rule.pattern.finditer(line):
                    n += 1
                    result.hits.append(Hit(rule.rule_id, rel, i, raw_lines[i - 1].strip()))
            if n:
                result.counts.setdefault(rule.rule_id, {})[rel] = n
    return result


def tracked_forbidden(root: Path) -> list[str]:
    import subprocess

    try:
        out = subprocess.run(
            ["git", "ls-files"], cwd=root, capture_output=True, text=True, check=True
        ).stdout.splitlines()
    except (OSError, subprocess.CalledProcessError):
        return []
    return [p for p in out if any(rx.search(p) for rx in FORBIDDEN_TRACKED)]


def compare(current: dict[str, dict[str, int]], baseline: dict[str, dict[str, int]]):
    regressions: list[tuple[str, str, int, int]] = []
    improvements: list[tuple[str, str, int, int]] = []
    for rule in RULES:
        cur = current.get(rule.rule_id, {})
        base = baseline.get(rule.rule_id, {})
        for rel, n in cur.items():
            allowed = base.get(rel, 0)
            if n > allowed:
                regressions.append((rule.rule_id, rel, allowed, n))
        for rel, allowed in base.items():
            n = cur.get(rel, 0)
            if n < allowed:
                improvements.append((rule.rule_id, rel, allowed, n))
    return regressions, improvements


def baseline_raises(old: dict[str, dict[str, int]], new: dict[str, dict[str, int]]) -> list[tuple[str, str, int, int]]:
    """Entries where `new` allows more violations than `old` (including brand-new entries)."""
    out: list[tuple[str, str, int, int]] = []
    for rule_id, files in new.items():
        for rel, n in files.items():
            before = old.get(rule_id, {}).get(rel, 0)
            if n > before:
                out.append((rule_id, rel, before, n))
    return out


def baseline_at_ref(root: Path, ref: str) -> dict[str, dict[str, int]] | None:
    import subprocess

    try:
        out = subprocess.run(
            ["git", "show", f"{ref}:{BASELINE_NAME}"], cwd=root, capture_output=True, text=True, check=True
        ).stdout
    except (OSError, subprocess.CalledProcessError):
        return None
    return json.loads(out)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", type=Path, default=ROOT)
    ap.add_argument("--baseline", type=Path, default=None)
    ap.add_argument("--write-baseline", action="store_true")
    ap.add_argument(
        "--against",
        metavar="REF",
        help="also fail if the baseline file raises any allowance compared with the copy at REF",
    )
    args = ap.parse_args(argv)

    root = args.root.resolve()
    baseline_path = args.baseline or root / BASELINE_NAME
    result = scan(root)

    if args.write_baseline:
        data = {r.rule_id: dict(sorted(result.counts.get(r.rule_id, {}).items())) for r in RULES}
        baseline_path.write_text(json.dumps(data, indent=2, sort_keys=False) + "\n", encoding="utf-8")
        print(f"wrote {baseline_path.relative_to(root) if baseline_path.is_relative_to(root) else baseline_path}")
        return 0

    baseline = json.loads(baseline_path.read_text(encoding="utf-8")) if baseline_path.exists() else {}
    regressions, improvements = compare(result.counts, baseline)
    why = {r.rule_id: r.why for r in RULES}
    failed = False

    for rule_id, rel, allowed, n in regressions:
        failed = True
        print(f"FAIL [{rule_id}] {rel}: {n} occurrence(s), baseline allows {allowed}")
        print(f"     why: {why[rule_id]}")
        shown = [h for h in result.hits if h.rule_id == rule_id and h.rel == rel][:5]
        for h in shown:
            print(f"     {rel}:{h.line}: {h.text[:120]}")

    if args.against:
        old = baseline_at_ref(root, args.against)
        if old is not None:
            for rule_id, rel, before, n in baseline_raises(old, baseline):
                failed = True
                print(f"FAIL [baseline-raised] {rule_id} {rel}: allowance {before} -> {n} (fix the code instead)")

    for bad in tracked_forbidden(root):
        failed = True
        print(f"FAIL [tracked-artifact] {bad}: generated/personal file must not be committed")

    if improvements and not failed:
        print(
            f"note: {len(improvements)} baseline entr{'y' if len(improvements) == 1 else 'ies'} improved; "
            "run with --write-baseline to lock in the lower counts"
        )
    if failed:
        print("\nFix the new occurrence(s). Raising the baseline needs a reviewer-visible justification.")
        return 1
    print(f"firmware rules: OK ({len(RULES)} rules, ratchet against {BASELINE_NAME})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
