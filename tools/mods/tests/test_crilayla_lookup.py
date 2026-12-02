"""Where the C CRILAYLA helper is loaded from. Run: python3 -m pytest tools/mods/tests/test_crilayla_lookup.py"""
import os
import sys

import helpers  # noqa: F401  (puts modconv on the path)
from modconv.cri import crilayla


def test_checkout_builds_into_the_cache(monkeypatch):
    monkeypatch.delattr(sys, "frozen", raising=False)
    assert crilayla.bundled_library_path() is None
    assert crilayla._library_path().startswith(crilayla._CACHE)


def test_frozen_build_uses_the_bundled_helper(monkeypatch, tmp_path):
    (tmp_path / "crilayla.so").write_bytes(b"")
    monkeypatch.setattr(sys, "frozen", True, raising=False)
    monkeypatch.setattr(sys, "_MEIPASS", str(tmp_path), raising=False)
    assert crilayla._library_path() == os.path.join(str(tmp_path), "crilayla.so")


def test_frozen_build_without_the_helper_falls_back_to_the_cache(monkeypatch, tmp_path):
    monkeypatch.setattr(sys, "frozen", True, raising=False)
    monkeypatch.setattr(sys, "_MEIPASS", str(tmp_path), raising=False)
    assert crilayla._library_path().startswith(crilayla._CACHE)
