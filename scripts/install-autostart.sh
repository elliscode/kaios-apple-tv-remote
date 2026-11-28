#!/usr/bin/env bash
# Makes the Apple TV remote server start automatically at login (a macOS launchd agent) and
# restart by itself if it crashes. Run it once on the Mac mini that hosts the site:
#
#   scripts/install-autostart.sh              install (or reinstall) and start it now
#   scripts/install-autostart.sh --uninstall  stop it and remove it
#
# Caddy is not managed here: it's the android-on-kaios Caddy (its Caddyfile has the
# appletv.elliscode.com block), started by that repo's own install-autostart.sh.
#
# Logs go to logs/server.log in this folder; login codes are there: tail -f logs/server.log
# Same pattern as ../android-on-kaios/scripts/install-autostart.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
REPO="$(pwd)"
AGENTS_DIR="${LAUNCH_AGENTS_DIR:-$HOME/Library/LaunchAgents}"
LABEL="com.elliscode.appletv-remote.server"
PLIST="$AGENTS_DIR/$LABEL.plist"
DOMAIN="gui/$(id -u)"

launchctl bootout "$DOMAIN/$LABEL" 2>/dev/null || true

if [ "${1:-}" = "--uninstall" ]; then
  rm -f "$PLIST"
  echo "Autostart removed."
  exit 0
fi

[ -x .venv/bin/python ] || { echo "No .venv: run scripts/setup.sh first" >&2; exit 1; }
[ -f tvs.json ] || echo "Warning: no tvs.json yet. Pair the TVs with: .venv/bin/python scripts/pair.py" >&2

mkdir -p "$AGENTS_DIR" "$REPO/logs"
cat > "$PLIST" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key>
  <string>$LABEL</string>
  <key>ProgramArguments</key>
  <array>
    <string>$REPO/.venv/bin/python</string>
    <string>$REPO/server/app.py</string>
  </array>
  <key>WorkingDirectory</key>
  <string>$REPO</string>
  <key>EnvironmentVariables</key>
  <dict>
    <key>PATH</key>
    <string>/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin</string>
    <key>PYTHONUNBUFFERED</key>
    <string>1</string>
  </dict>
  <key>RunAtLoad</key>
  <true/>
  <key>KeepAlive</key>
  <true/>
  <key>ThrottleInterval</key>
  <integer>10</integer>
  <key>StandardOutPath</key>
  <string>$REPO/logs/server.log</string>
  <key>StandardErrorPath</key>
  <string>$REPO/logs/server.log</string>
</dict>
</plist>
EOF
plutil -lint -s "$PLIST"

if [ -n "${NO_LOAD:-}" ]; then
  echo "Wrote $PLIST (not loaded)."
  exit 0
fi
launchctl bootstrap "$DOMAIN" "$PLIST"
echo "Autostart installed and started. Login codes: tail -f $REPO/logs/server.log"
echo "Stop any copy you started by hand first, or it will clash on port 8082."
