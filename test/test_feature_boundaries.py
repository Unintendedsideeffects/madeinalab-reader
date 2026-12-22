import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest


REPO_ROOT = Path(__file__).resolve().parents[1]
SCRIPT = REPO_ROOT / "scripts" / "check_feature_boundaries.sh"

# Non-feature ENABLE_* build flags declared outside config/features.yaml.
UNDECLARED_ENABLE_ALLOWLIST: dict[str, str] = {
    "ENABLE_SERIAL_LOG": (
        "Build-system serial logging toggle defined via -DENABLE_SERIAL_LOG in "
        "platformio.ini (not a feature flag)."
    ),
}

_ENABLE_MACRO_RE = re.compile(r"\bENABLE_[A-Z0-9_]+\b")
_DEFINE_ENABLE_RE = re.compile(r"^\s*#\s*define\s+(ENABLE_[A-Z0-9_]+)\b", re.M)
_COMMENT_RE = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)
_CPP_SUFFIXES = frozenset({".c", ".cc", ".cpp", ".h", ".hpp"})


def _declared_enable_macros(repo_root: Path) -> set[str]:
    scripts_dir = str(repo_root / "scripts")
    if scripts_dir not in sys.path:
        sys.path.insert(0, scripts_dir)
    from feature_manifest import load_manifest

    manifest = load_manifest(repo_root / "config" / "features.yaml")
    declared = set(manifest.known_input_macros())
    if manifest.compile is not None:
        for rule in manifest.compile.constraints:
            if rule.rule_type == "derived_ifndef" and rule.macro:
                declared.add(rule.macro)

    flags_header = repo_root / "include" / "FeatureFlags.h"
    if flags_header.is_file():
        declared.update(_DEFINE_ENABLE_RE.findall(flags_header.read_text(encoding="utf-8")))
    return declared


def _strip_comments_preserving_newlines(text: str) -> str:
    return _COMMENT_RE.sub(lambda m: "\n" * m.group(0).count("\n"), text)


def _find_undeclared_enable_macros(repo_root: Path, declared: set[str]) -> dict[str, list[str]]:
    undeclared: dict[str, list[str]] = {}
    for root_name in ("src", "lib"):
        base = repo_root / root_name
        if not base.exists():
            continue
        for path in sorted(base.rglob("*")):
            if not path.is_file() or path.suffix not in _CPP_SUFFIXES:
                continue
            if "third_party" in path.parts:
                continue
            rel = path.relative_to(repo_root)
            stripped = _strip_comments_preserving_newlines(path.read_text(encoding="utf-8", errors="replace"))
            for lineno, line in enumerate(stripped.splitlines(), 1):
                for match in _ENABLE_MACRO_RE.finditer(line):
                    name = match.group(0)
                    if name in declared or name in UNDECLARED_ENABLE_ALLOWLIST:
                        continue
                    undeclared.setdefault(name, []).append(f"{rel}:{lineno}")
    return undeclared


def _git(repo: Path, *args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["git", *args], cwd=repo, check=True, text=True, capture_output=True
    )


@pytest.fixture
def repo(tmp_path: Path) -> Path:
    (tmp_path / "scripts").mkdir()
    (tmp_path / "src").mkdir()
    shutil.copy2(SCRIPT, tmp_path / "scripts" / SCRIPT.name)
    (tmp_path / "src" / "App.cpp").write_text("#if ENABLE_EXISTING\n#endif\n")
    _git(tmp_path, "init", "-q")
    _git(tmp_path, "config", "user.email", "ci@example.invalid")
    _git(tmp_path, "config", "user.name", "CI Test")
    _git(tmp_path, "add", "scripts", "src")
    _git(tmp_path, "commit", "-qm", "baseline")
    return tmp_path


def _check(repo: Path) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["bash", "scripts/check_feature_boundaries.sh", "HEAD"],
        cwd=repo,
        text=True,
        capture_output=True,
    )


def test_existing_debt_and_removal_pass(repo: Path):
    assert _check(repo).returncode == 0
    (repo / "src" / "App.cpp").write_text("int app = 0;\n")
    assert _check(repo).returncode == 0


def test_new_guard_fails(repo: Path):
    with (repo / "src" / "App.cpp").open("a") as source:
        source.write("#if ENABLE_NEW\n#endif\n")
    result = _check(repo)
    assert result.returncode == 1
    assert "src/App.cpp:#if ENABLE_NEW" in result.stdout


def test_duplicate_guard_fails(repo: Path):
    with (repo / "src" / "App.cpp").open("a") as source:
        source.write("#if ENABLE_EXISTING\n#endif\n")
    assert _check(repo).returncode == 1


def test_untracked_backup_is_ignored(repo: Path):
    (repo / "src" / "App.cpp.orig").write_text("#if ENABLE_BACKUP\n#endif\n")
    assert _check(repo).returncode == 0


@pytest.mark.parametrize(
    "path",
    [
        "src/core/Core.cpp",
        "src/features/example/Registration.cpp",
        "src/network/ota/OtaWebCheck.cpp",
    ],
)
def test_approved_paths_are_ignored(repo: Path, path: str):
    target = repo / path
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text("#if ENABLE_ALLOWED\n#endif\n")
    _git(repo, "add", path)
    assert _check(repo).returncode == 0


def test_all_enable_macros_in_src_and_lib_are_declared():
    declared = _declared_enable_macros(REPO_ROOT)
    undeclared = _find_undeclared_enable_macros(REPO_ROOT, declared)
    assert not undeclared, (
        "Found ENABLE_* macro(s) in src/ or lib/ not declared in config/features.yaml or include/FeatureFlags.h:\n"
        + "\n".join(f"  {name}: {', '.join(locs)}" for name, locs in sorted(undeclared.items()))
    )


def test_undeclared_enable_macro_detector_catches_typo(tmp_path: Path):
    src_dir = tmp_path / "src" / "features" / "demo"
    src_dir.mkdir(parents=True)
    (src_dir / "Demo.cpp").write_text(
        "// Comment mentioning ENABLE_COMMENT_ONLY is ignored\n"
        "#ifdef ENABLE_SERIAL_LOG\n"
        "#endif\n"
        "#if ENABLE_DICTIONARY_LOOKUP && ENABLE_STARDICT_DICTIONARY\n"
        "#endif\n",
        encoding="utf-8",
    )
    undeclared = _find_undeclared_enable_macros(tmp_path, {"ENABLE_STARDICT_DICTIONARY"})
    assert list(undeclared.keys()) == ["ENABLE_DICTIONARY_LOOKUP"]
    assert undeclared["ENABLE_DICTIONARY_LOOKUP"] == ["src/features/demo/Demo.cpp:4"]
