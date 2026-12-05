"""check_agent_docs.py must catch the drift classes that rotted the old 41 KB CLAUDE.md."""

import os
import subprocess
from pathlib import Path

SCRIPT = Path(__file__).parents[1] / "scripts" / "check_agent_docs.py"


def _repo(tmp_path: Path, claude: str, skills: dict[str, str] | None = None) -> Path:
    (tmp_path / "src").mkdir()
    (tmp_path / "src" / "Thing.cpp").write_text("bool makeThing() { return Widget::build(); }\n")
    (tmp_path / "docs").mkdir()
    (tmp_path / "docs" / "real.md").write_text("x\n")
    (tmp_path / "CLAUDE.md").write_text(claude)
    for rel, text in (skills or {}).items():
        p = tmp_path / ".claude" / "skills" / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)
    return tmp_path


def _run(root: Path) -> tuple[int, str]:
    proc = subprocess.run(["python3", str(SCRIPT), "--root", str(root)], capture_output=True, text=True)
    return proc.returncode, proc.stdout


def test_clean_doc_passes(tmp_path):
    rc, out = _run(_repo(tmp_path, "Use `makeThing()` and `Widget::build`; see `docs/real.md` and [x](docs/real.md).\n"))
    assert rc == 0, out


def test_oversized_root_file_fails(tmp_path):
    rc, out = _run(_repo(tmp_path, "word " * 1000))
    assert rc == 1 and "budget" in out


def test_oversized_skill_fails(tmp_path):
    rc, out = _run(_repo(tmp_path, "ok\n", {"big/SKILL.md": "word " * 800}))
    assert rc == 1 and "big/SKILL.md" in out


def test_line_number_citation_fails(tmp_path):
    rc, out = _run(_repo(tmp_path, "See src/Thing.cpp:12 for the pattern.\n"))
    assert rc == 1 and "line-number citation" in out


def test_missing_path_fails(tmp_path):
    rc, out = _run(_repo(tmp_path, "Read `docs/gone.md` first.\n"))
    assert rc == 1 and "docs/gone.md" in out


def test_missing_link_target_fails(tmp_path):
    rc, out = _run(_repo(tmp_path, "Read [this](docs/gone.md).\n"))
    assert rc == 1 and "link target" in out


def test_missing_symbol_fails(tmp_path):
    rc, out = _run(_repo(tmp_path, "Call `exitActivity()` then `Widget::destroyAll`.\n"))
    assert rc == 1
    assert "exitActivity()" in out and "Widget::destroyAll" in out


def test_symlinked_root_file_fails(tmp_path):
    root = _repo(tmp_path, "ok\n")
    (root / "CLAUDE.md").unlink()
    (root / "docs" / "guide.md").write_text("ok\n")
    os.symlink("docs/guide.md", root / "CLAUDE.md")
    rc, out = _run(root)
    assert rc == 1 and "symlink" in out


def test_repo_agent_docs_pass():
    rc, out = _run(SCRIPT.parents[1])
    assert rc == 0, out
