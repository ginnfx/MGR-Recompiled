"""Save conversion works without numpy. Run: python3 -m pytest tools/mods/tests/test_no_numpy.py"""
import os
import subprocess
import sys

import pytest

from helpers import REPO

TOOLS = os.path.join(REPO, "tools", "mods")
SAVE = os.path.join(REPO, "private", "mods-downloads", "saves", "ng", "MGR.sav")
# Blocks "import numpy" in the child process the same way a missing install does.
NO_NUMPY = "import sys; sys.modules['numpy'] = None; sys.path.insert(0, sys.argv[1]); "


def run_without_numpy(code, *args):
    return subprocess.run([sys.executable, "-c", NO_NUMPY + code, TOOLS, *args],
                          capture_output=True, text=True, timeout=120)


def test_entry_point_imports_without_numpy():
    result = run_without_numpy("import mgr_modconv, modconv.run, modconv.formats.save")
    assert result.returncode == 0, result.stderr


def test_mod_conversion_needs_numpy_only_when_it_runs():
    result = run_without_numpy("from modconv import formats; formats.registry()")
    assert "numpy" in result.stderr


@pytest.mark.skipif(not os.path.exists(SAVE), reason="sample PC save not found")
def test_save_converts_without_numpy(tmp_path):
    code = "import mgr_modconv; sys.exit(mgr_modconv.main([sys.argv[2], sys.argv[3], '--json']))"
    result = run_without_numpy(code, SAVE, str(tmp_path / "out"))
    assert result.returncode == 0, result.stderr
    assert (tmp_path / "out" / "modconv-report.json").exists()
