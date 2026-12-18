#!/usr/bin/env bash
# Invoked by Wine's winebrowser (Browsers list). Captures Discord OAuth URL then opens it.
set -euo pipefail
URL="${1:-}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
OUT="$SCRIPT_DIR/discord_authorize.url"

if [[ -z "$URL" ]]; then
  exit 1
fi

printf '%s\n' "$URL" >"$OUT"
printf 'pv_capture_url: wrote %s\n' "$OUT" >&2
printf 'pv_capture_url: %s\n' "$URL" >&2

# Wine often invokes this with a stripped environment — export a usable session.
export DISPLAY="${DISPLAY:-:0}"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
export DBUS_SESSION_BUS_ADDRESS="${DBUS_SESSION_BUS_ADDRESS:-unix:path=${XDG_RUNTIME_DIR}/bus}"

for opener in /usr/bin/xdg-open xdg-open /usr/bin/gio gio /usr/bin/firefox firefox; do
  if [[ "$opener" == */gio || "$opener" == "gio" ]]; then
    if command -v "${opener##*/}" >/dev/null 2>&1 || [[ -x "$opener" ]]; then
      "$opener" open "$URL" && exit 0
    fi
    continue
  fi
  if [[ -x "$opener" ]] || command -v "$opener" >/dev/null 2>&1; then
    exec "$opener" "$URL"
  fi
done
# Still leave the URL file for run-voice-host.sh's watcher / manual paste.
exit 0
