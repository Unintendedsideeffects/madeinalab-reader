"""scripts/list_changed_cpp.sh must see committed, staged and untracked C++ changes.

check_all.sh used to diff against HEAD only, so once an agent had committed its work the
clang-format gate saw nothing and let unformatted code through.
"""

import subprocess
from pathlib import Path

SCRIPT = Path(__file__).parents[1] / "scripts" / "list_changed_cpp.sh"


def _git(root, *args):
    subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *args], cwd=root, check=True, capture_output=True)


def test_lists_committed_and_untracked_but_not_vendored(tmp_path):
    (tmp_path / "src").mkdir()
    (tmp_path / "lib/Lua").mkdir(parents=True)
    (tmp_path / "src/old.cpp").write_text("int a;\n")
    _git(tmp_path, "init", "-q")
    _git(tmp_path, "add", "-A")
    _git(tmp_path, "commit", "-q", "-m", "base")
    (tmp_path / "src/committed.cpp").write_text("int b;\n")
    (tmp_path / "lib/Lua/vendored.c").write_text("int v;\n")
    _git(tmp_path, "add", "-A")
    _git(tmp_path, "commit", "-q", "-m", "work")
    (tmp_path / "src/new.h").write_text("int c;\n")
    proc = subprocess.run(["bash", str(SCRIPT), "HEAD~1"], cwd=tmp_path, capture_output=True, text=True)
    assert proc.returncode == 0, proc.stderr
    assert sorted(proc.stdout.split()) == ["src/committed.cpp", "src/new.h"]
