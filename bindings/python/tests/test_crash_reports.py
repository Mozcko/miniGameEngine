"""Crash reports (#539)"""

import os
import subprocess
import sys

import mge

DIE = """
import ctypes, sys
import mge
mge.install_crash_reports(sys.argv[1], "Snake 1.0")
mge.set_crash_note("level", "7")
if sys.argv[2] == "native":
    ctypes.string_at(0)
raise RuntimeError("no more apples")
"""


def die(tmp_path, how):
    env = {**os.environ, "PYTHONPATH": os.pathsep.join(p for p in sys.path if p)}
    run = subprocess.run([sys.executable, "-c", DIE, str(tmp_path), how], env=env, capture_output=True, text=True)
    assert run.returncode != 0
    (path,) = mge.find_crash_reports(str(tmp_path))
    with open(path) as file:
        text = file.read()
    assert "Crash report of Snake 1.0" in text and "level: 7" in text
    return text, run.stderr


def test_exceptions_and_native_crashes(tmp_path):
    text, stderr = die(tmp_path / "python", "exception")
    assert "RuntimeError: no more apples" in text and "Traceback" in text
    assert "no more apples" in stderr
    text, _ = die(tmp_path / "native", "native")
    assert "invalid memory access" in text or "SIG" in text


def test_written_by_the_game(tmp_path, monkeypatch):
    monkeypatch.setenv("MGE_USER_DATA_DIR", str(tmp_path / "data"))
    assert mge.user_data_path("Studio", "Snake").startswith(str(tmp_path / "data"))
    assert mge.write_crash_report("not installed") == ""
    hook = sys.excepthook
    mge.install_crash_reports(str(tmp_path / "crashes"), max_reports=2, signals=False)
    path = mge.write_crash_report("a save that can't be read")
    assert mge.find_crash_reports(str(tmp_path / "crashes")) == [path]
    mge.remove_crash_reports()
    sys.excepthook = hook
