#!/usr/bin/env bash
# Creates .venv with pyatv. Run once per Mac (again after changing requirements.txt):
#
#   scripts/setup.sh
#
# Uses uv with the Python in .python-version (3.14, which pyatv 0.18 supports), so every Mac gets
# the same version whatever its system python3 is. Without uv it falls back to $PYTHON / python3.
set -euo pipefail
cd "$(dirname "$0")/.."
if command -v uv >/dev/null; then
  uv venv --allow-existing --python "$(cat .python-version)" .venv
  uv pip install --python .venv/bin/python -r requirements.txt
else
  PYTHON="${PYTHON:-python3}"
  echo "uv not found; using $(command -v "$PYTHON") ($("$PYTHON" --version))"
  "$PYTHON" -m venv .venv
  .venv/bin/pip install --quiet -r requirements.txt
fi
.venv/bin/python -c "import sys, pyatv.const as c; print('pyatv', c.__version__, 'on Python', sys.version.split()[0])"
echo
echo "Next: pair each Apple TV:   .venv/bin/python scripts/pair.py"
echo "Then start the server:      .venv/bin/python server/app.py"
