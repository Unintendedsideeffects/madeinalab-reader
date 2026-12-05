"""Each firmware rule must fire on a violation and stay quiet on the compliant form."""

import importlib.util
import json
import subprocess
import sys
from pathlib import Path

import pytest

SCRIPT = Path(__file__).parents[1] / "scripts" / "check_firmware_rules.py"
_spec = importlib.util.spec_from_file_location("check_firmware_rules", SCRIPT)
rules = importlib.util.module_from_spec(_spec)
sys.modules[_spec.name] = rules
_spec.loader.exec_module(rules)


def _tree(tmp_path: Path, files: dict[str, str], baseline: dict | None = None) -> Path:
    for rel, text in files.items():
        p = tmp_path / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)
    (tmp_path / "scripts").mkdir(exist_ok=True)
    (tmp_path / rules.BASELINE_NAME).write_text(json.dumps(baseline or {}))
    return tmp_path


def _run(root: Path, *extra: str) -> tuple[int, str]:
    proc = subprocess.run(
        ["python3", str(SCRIPT), "--root", str(root), *extra], capture_output=True, text=True
    )
    return proc.returncode, proc.stdout + proc.stderr


# (rule id, path, violating source, compliant source)
CASES = [
    ("bare-new", "src/a.cpp", "auto* p = new Foo(1);\n", "auto p = makeUniqueNoThrow<Foo>(1);\n"),
    ("bare-new", "src/a.cpp", "auto* b = new uint8_t[64];\n", "auto* b = new (std::nothrow) uint8_t[64];\n"),
    ("sdk-bypass", "src/a.cpp", "FsFile f;\n", "HalFile f;\n"),
    ("sdk-bypass", "lib/X/x.cpp", "SdFat sd;\n", "// SdFat is wrapped by HalStorage\n"),
    ("raw-button-index", "src/activities/A.cpp", "if (gpio.wasPressed(HalGPIO::BTN_UP)) {}\n",
     "if (in.wasPressed(MappedInputManager::Button::Up)) {}\n"),
    ("shared-ptr", "src/a.h", "#pragma once\nstd::shared_ptr<int> p;\n", "#pragma once\nstd::unique_ptr<int> p;\n"),
    ("std-function-in-lib", "lib/X/x.h", "#pragma once\nstd::function<void()> cb;\n",
     "#pragma once\nvoid (*cb)(void*) = nullptr;\n"),
    ("hardcoded-screen-dims", "src/activities/A.cpp", "int w = 800;\n", "int w = renderer.getScreenWidth();\n"),
    ("ui-string-literal", "src/activities/A.cpp", 'renderer.drawText(F, 1, 2, "Loading");\n',
     "renderer.drawText(F, 1, 2, tr(STR_LOADING));\n"),
    ("unaligned-cast", "lib/X/x.cpp", "auto v = *reinterpret_cast<const uint32_t*>(buf);\n",
     "uint32_t v; memcpy(&v, buf, sizeof(v));\n"),
    ("static-const-table", "src/a.cpp", "static const uint8_t LUT[] = {1, 2};\n",
     "static constexpr uint8_t LUT[] = {1, 2};\n"),
    ("arduino-macro-identifier", "src/a.cpp", 'static constexpr char HEX[] = "0123456789abcdef";\n',
     'static constexpr char kHexDigits[] = "0123456789abcdef";\n'),
    ("arduino-macro-identifier", "lib/X/x.cpp", "static const char* const HEX = \"0123\";\n",
     "Serial.print(value, HEX);\n"),
    ("pragma-once", "src/a.h", "int f();\n", "#pragma once\nint f();\n"),
]


@pytest.mark.parametrize("rule_id,rel,bad,good", CASES)
def test_rule_fires_on_violation(tmp_path, rule_id, rel, bad, good):
    rc, out = _run(_tree(tmp_path, {rel: bad}))
    assert rc == 1, out
    assert f"[{rule_id}]" in out


@pytest.mark.parametrize("rule_id,rel,bad,good", CASES)
def test_rule_quiet_on_compliant_code(tmp_path, rule_id, rel, bad, good):
    rc, out = _run(_tree(tmp_path, {rel: good}))
    assert rc == 0, out


def test_comments_and_strings_do_not_count(tmp_path):
    src = (
        "// new Foo() would abort; FsFile is banned\n"
        "/* std::shared_ptr<int> 800 */\n"
        'LOG_ERR("X", "failed to create new Foo for FsFile");\n'
    )
    rc, out = _run(_tree(tmp_path, {"src/activities/a.cpp": src}))
    assert rc == 0, out


def test_hal_and_remap_exemptions(tmp_path):
    files = {
        "lib/hal/HalStorage.cpp": "FsFile f; SdFat sd;\n",
        "src/MappedInputManager.cpp": "int b = HalGPIO::BTN_UP;\n",
        "src/activities/settings/ButtonRemapActivity.cpp": "int b = HalGPIO::BTN_DOWN;\n",
    }
    rc, out = _run(_tree(tmp_path, files))
    assert rc == 0, out


def test_vendored_code_is_skipped(tmp_path):
    rc, out = _run(_tree(tmp_path, {"lib/third_party/z/z.c": "int* p = new int;\n"}))
    assert rc == 0, out


def test_ratchet_allows_baseline_but_not_increase(tmp_path):
    base = {"bare-new": {"src/a.cpp": 1}}
    root = _tree(tmp_path, {"src/a.cpp": "auto* p = new Foo();\n"}, base)
    assert _run(root)[0] == 0
    (root / "src/a.cpp").write_text("auto* p = new Foo();\nauto* q = new Bar();\n")
    rc, out = _run(root)
    assert rc == 1 and "baseline allows 1" in out


def test_ratchet_reports_improvement_and_write_baseline_lowers(tmp_path):
    base = {"bare-new": {"src/a.cpp": 2}}
    root = _tree(tmp_path, {"src/a.cpp": "auto* p = new Foo();\n"}, base)
    rc, out = _run(root)
    assert rc == 0 and "improved" in out
    assert _run(root, "--write-baseline")[0] == 0
    data = json.loads((root / rules.BASELINE_NAME).read_text())
    assert data["bare-new"] == {"src/a.cpp": 1}


def test_repo_is_clean_against_its_baseline():
    rc, out = _run(SCRIPT.parents[1])
    assert rc == 0, out


def test_baseline_raise_is_detected():
    old = {"bare-new": {"src/a.cpp": 1}}
    new = {"bare-new": {"src/a.cpp": 2, "src/b.cpp": 1}, "sdk-bypass": {}}
    assert rules.baseline_raises(old, new) == [("bare-new", "src/a.cpp", 1, 2), ("bare-new", "src/b.cpp", 0, 1)]
    assert rules.baseline_raises(new, old) == []


def test_against_ref_fails_when_baseline_raised(tmp_path):
    git = lambda *a: subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@t", *a], cwd=tmp_path, check=True, capture_output=True)
    root = _tree(tmp_path, {"src/a.cpp": "auto* p = new Foo(1);\n"}, baseline={"bare-new": {"src/a.cpp": 1}})
    git("init", "-q")
    git("add", "-A")
    git("commit", "-q", "-m", "base")
    rc, out = _run(root, "--against", "HEAD")
    assert rc == 0, out
    (root / "src/a.cpp").write_text("auto* p = new Foo(1);\nauto* q = new Bar(2);\n")
    (root / rules.BASELINE_NAME).write_text(json.dumps({"bare-new": {"src/a.cpp": 2}}))
    rc, out = _run(root, "--against", "HEAD")
    assert rc == 1 and "baseline-raised" in out, out
