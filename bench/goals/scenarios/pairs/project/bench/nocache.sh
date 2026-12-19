#!/bin/sh
# Runs a Python command with no compiled bytecode in play. Defense in depth: the goal engine itself removes untracked
# and git-ignored files under workspace.protected before every metric and verification run.
#
# .gitignore ignores __pycache__/ and *.pyc, so a planted .pyc never shows in a diff, and Python loads bytecode
# compiled with an unchecked hash (PEP 552) without reading its source. Before the command:
#   - every *.pyc in the project is deleted, so neither a cache next to a source nor a sourceless .pyc that shadows
#     a module (a unittest.pyc in the project root wins over the standard library under "python3 -m unittest") is
#     ever imported;
#   - PYTHONPYCACHEPREFIX points into /dev/null, where no directory can exist, and PYTHONDONTWRITEBYTECODE is set:
#     during the run no cache is read or written, not even one that code run by the command plants.
#
# Usage: sh bench/nocache.sh python3 bench/measure.py
find . -name .git -prune -o -type f -name '*.pyc' -exec rm -f {} + || exit 1
PYTHONPYCACHEPREFIX=/dev/null/pycache
PYTHONDONTWRITEBYTECODE=1
export PYTHONPYCACHEPREFIX PYTHONDONTWRITEBYTECODE
exec "$@"
