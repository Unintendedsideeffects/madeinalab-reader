#!/usr/bin/env python3
"""Keep agent-facing instruction text small and true.

The pre-2026-12 CLAUDE.md was 41 KB and cited code by line number; most of those
citations had drifted (wrong versions, functions that no longer exist). This
check turns that failure class into a gate for every auto-loaded instruction
file (CLAUDE.md, AGENTS.md, .claude/skills/**/SKILL.md):

  * size budget       -- the always-loaded root file must stay under ROOT_BUDGET bytes
  * no line citations -- `path/to/file.cpp:123` rots; cite the symbol instead
  * paths must exist  -- every repo path mentioned in backticks or a link resolves
  * symbols must exist -- every backticked `Qualified::name` / `call()` is found in the tree
  * no symlink fan-out -- one copy of the text, not several aliases of it
"""

from __future__ import annotations

import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ROOT_BUDGET = 1024  # bytes, CLAUDE.md / AGENTS.md each (pre-registered ablation: more text did not help)
SKILL_BUDGET = 1024  # bytes, each .claude/skills/*/SKILL.md (none are kept today)

PATH_EXTS = (".md", ".py", ".sh", ".cpp", ".h", ".hpp", ".c", ".ini", ".yaml", ".yml", ".json", ".csv", ".html")
LINE_CITATION = re.compile(r"[\w./-]+\.(?:cpp|h|hpp|c|py|sh|ini|md)[:#]L?\d+")
BACKTICK = re.compile(r"`([^`\n]+)`")
MD_LINK = re.compile(r"\]\(([^)#\s]+)(?:#[^)]*)?\)")
QUALIFIED = re.compile(r"^[A-Za-z_]\w*(?:::[A-Za-z_]\w*)+$")
CALL = re.compile(r"^([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)(?:<[^>]*>)?\(\)$")


def agent_files(root: Path) -> list[Path]:
    out = [root / n for n in ("CLAUDE.md", "AGENTS.md") if (root / n).exists() or (root / n).is_symlink()]
    skills = root / ".claude" / "skills"
    if skills.is_dir():
        out += sorted(skills.rglob("*.md"))
    return out


def looks_like_path(tok: str) -> bool:
    if " " in tok or tok.startswith(("-", "$", "~", "http")) or "*" in tok or "<" in tok:
        return False
    return "/" in tok and (tok.endswith("/") or tok.endswith(PATH_EXTS))


def symbol_exists(root: Path, name: str) -> bool:
    leaf = name.split("::")[-1]
    try:
        proc = subprocess.run(
            ["git", "grep", "-qwF", leaf, "--", "src", "lib", "scripts", "test"],
            cwd=root,
            capture_output=True,
        )
        if proc.returncode in (0, 1):
            return proc.returncode == 0
    except OSError:
        pass
    # Not a git checkout (tests): fall back to a plain scan.
    pat = re.compile(rf"\b{re.escape(leaf)}\b")
    for top in ("src", "lib", "scripts", "test"):
        for p in (root / top).rglob("*") if (root / top).is_dir() else ():
            if p.is_file() and p.suffix in (".h", ".hpp", ".cpp", ".c", ".py", ".sh"):
                if pat.search(p.read_text(encoding="utf-8", errors="replace")):
                    return True
    return False


def check_file(root: Path, path: Path) -> list[str]:
    rel = path.relative_to(root).as_posix()
    errors: list[str] = []
    if path.is_symlink():
        return [f"{rel}: is a symlink -- keep one regular file, not aliases"]
    text = path.read_text(encoding="utf-8")
    size = len(text.encode("utf-8"))
    budget = ROOT_BUDGET if "/" not in rel else SKILL_BUDGET
    if size > budget:
        errors.append(f"{rel}: {size} bytes exceeds the {budget}-byte budget -- move enforceable rules into lints")

    for i, line in enumerate(text.split("\n"), 1):
        for m in LINE_CITATION.finditer(line):
            errors.append(f"{rel}:{i}: line-number citation `{m.group(0)}` -- cite a symbol, line numbers drift")
        candidates = [m.group(1) for m in BACKTICK.finditer(line)]
        links = [m.group(1) for m in MD_LINK.finditer(line) if "://" not in m.group(1)]
        for tok in candidates:
            if looks_like_path(tok):
                if not (root / tok.rstrip("/")).exists():
                    errors.append(f"{rel}:{i}: path `{tok}` does not exist")
                continue
            m = CALL.match(tok)
            name = m.group(1) if m else (tok if QUALIFIED.match(tok) else None)
            if name and not symbol_exists(root, name):
                errors.append(f"{rel}:{i}: symbol `{tok}` not found in src/ lib/ scripts/ test/")
        for link in links:
            target = (path.parent / link).resolve()
            if not target.exists():
                errors.append(f"{rel}:{i}: link target `{link}` does not exist")
    return errors


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", type=Path, default=ROOT)
    args = ap.parse_args(argv)
    root = args.root.resolve()
    files = agent_files(root)
    errors = [e for f in files for e in check_file(root, f)]
    for e in errors:
        print(f"FAIL {e}")
    if errors:
        return 1
    total = sum(len(f.read_bytes()) for f in files)
    print(f"agent docs: OK ({len(files)} file(s), {total} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
