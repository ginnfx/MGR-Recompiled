#!/bin/bash
# Retired: it made the game frontmost for every key press, which steals the owner's focus.
# Drive the game with a frame-keyed MGR_TEST_SCRIPT instead (see scripts/bench-postfx.sh and
# src/mgr_test_script.cpp): hidden window, scripted pad input.
echo "autopress.sh is retired (it steals focus); use MGR_TEST_SCRIPT, see scripts/bench-postfx.sh" >&2
exit 1
