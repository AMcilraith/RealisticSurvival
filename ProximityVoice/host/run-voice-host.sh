#!/usr/bin/env bash
# Run the Discord Social SDK voice host under Wine / Proton.
# Discord relays audio — you do NOT open UDP ports for friends.
#
# Usage:
#   ./run-voice-host.sh                          # auto-find Subnautica 2 config.toml
#   ./run-voice-host.sh /path/to/config.toml     # explicit config
#   PV_CONFIG=/path/to/config.toml ./run-voice-host.sh
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EXE="$SCRIPT_DIR/pv_voice_host.exe"
RELAY="$SCRIPT_DIR/pv_url_relay.exe"
PARTNER="$SCRIPT_DIR/discord_partner_sdk.dll"
PTHREAD="$SCRIPT_DIR/libwinpthread-1.dll"
HOST_LOG="$SCRIPT_DIR/proximity_voice_host.log"
AUTH_URL_FILE="$SCRIPT_DIR/discord_authorize.url"

# --- 64-bit Wine (ELFCLASS64) -------------------------------------------------
# System `wine` is often i386 and yields: wrong ELF class: ELFCLASS64
# when launching the PE32+ Discord host. Never run ./pv_voice_host (Linux stub).

is_64bit_elf() {
  local bin="$1"
  [[ -x "$bin" ]] || return 1
  # Prefer `file`; fall back to readelf / ELF header byte (EI_CLASS == 2).
  if command -v file >/dev/null 2>&1; then
    file -b "$bin" 2>/dev/null | grep -qE 'ELF 64-bit|x86-64|x86_64' && return 0
  fi
  if command -v readelf >/dev/null 2>&1; then
    readelf -h "$bin" 2>/dev/null | grep -q 'Class:[[:space:]]*ELF64' && return 0
  fi
  # EI_CLASS at offset 4: 1=32-bit, 2=64-bit
  local cls
  cls="$(od -An -t u1 -N 1 -j 4 "$bin" 2>/dev/null | tr -d ' ')"
  [[ "$cls" == "2" ]]
}

is_pe32_plus() {
  local bin="$1"
  [[ -f "$bin" ]] || return 1
  if command -v file >/dev/null 2>&1; then
    file -b "$bin" 2>/dev/null | grep -qE 'PE32\+|x86-64'
  else
    return 0
  fi
}

steam_library_commons() {
  local steam_roots=(
    "${STEAM_ROOT:-}"
    "$HOME/.steam/steam"
    "$HOME/.local/share/Steam"
    "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam"
    "/var/mnt/games/SteamLibrary"
    "/mnt/games/SteamLibrary"
  )
  local root library_file lib common
  local -a seen=()
  for root in "${steam_roots[@]}"; do
    [[ -n "$root" && -d "$root" ]] || continue
    for common in "$root/steamapps/common" "$root/common"; do
      [[ -d "$common" ]] || continue
      printf '%s\n' "$common"
      seen+=("$common")
    done
    library_file="$root/steamapps/libraryfolders.vdf"
    if [[ -f "$library_file" ]]; then
      while IFS= read -r lib; do
        common="$lib/steamapps/common"
        [[ -d "$common" ]] || continue
        printf '%s\n' "$common"
      done < <(sed -n 's/.*"path"[[:space:]]*"\([^"]*\)".*/\1/p' "$library_file" | sed 's#\\\\#/#g')
    fi
  done
}

find_proton_wine() {
  local names=(
    "Proton 11.0"
    "Proton - Experimental"
    "Proton Hotfix"
    "Proton 10.0"
    "Proton 9.0"
    "Proton Next"
    "Proton Experimental"
  )
  local common name winepath found
  while IFS= read -r common; do
    [[ -d "$common" ]] || continue
    for name in "${names[@]}"; do
      for winepath in \
        "$common/$name/files/bin/wine64" \
        "$common/$name/dist/bin/wine64" \
        "$common/$name/files/bin/wine" \
        "$common/$name/dist/bin/wine"; do
        if is_64bit_elf "$winepath"; then
          printf '%s\n' "$winepath"
          return 0
        fi
      done
    done
    found="$(find "$common" -maxdepth 3 \( \
      -path '*/Proton*/files/bin/wine64' -o -path '*/Proton*/dist/bin/wine64' \
      -o -path '*/Proton*/files/bin/wine' -o -path '*/Proton*/dist/bin/wine' \
      \) -type f -executable 2>/dev/null | sort | tail -1 || true)"
    if [[ -n "$found" ]] && is_64bit_elf "$found"; then
      printf '%s\n' "$found"
      return 0
    fi
  done < <(steam_library_commons | awk 'NF && !seen[$0]++')
  return 1
}

pick_wine() {
  local cand
  # Explicit override
  if [[ -n "${PV_WINE:-}" ]]; then
    if is_64bit_elf "$PV_WINE"; then
      printf '%s\n' "$PV_WINE"
      return 0
    fi
    echo "PV_WINE is not a 64-bit ELF: $PV_WINE" >&2
    return 1
  fi
  if cand="$(find_proton_wine)"; then
    printf '%s\n' "$cand"
    return 0
  fi
  for cand in "$(command -v wine64 2>/dev/null || true)" "$(command -v wine 2>/dev/null || true)"; do
    [[ -n "$cand" ]] || continue
    if is_64bit_elf "$cand"; then
      printf '%s\n' "$cand"
      return 0
    fi
    echo "Skipping 32-bit Wine (wrong ELF class risk): $cand" >&2
  done
  return 1
}

# --- Subnautica 2 config.toml autodetection -----------------------------------

config_candidates_from_host() {
  # Host layouts we ship:
  #   <game_root>/ProximityVoiceHost/          → <game_root>/Subnautica2/Binaries/... (Steam)
  #   <game_root>/ProximityVoiceHost/          → <game_root>/Binaries/...           (Modpack flat)
  #   Modpack/ProximityVoiceHost/              → Modpack/Subnautica2/Binaries/...
  local rel=(
    "../Subnautica2/Binaries/Win64/ue4ss/Mods/ProximityVoice/config.toml"
    "../Binaries/Win64/ue4ss/Mods/ProximityVoice/config.toml"
    "../../Subnautica2/Subnautica2/Binaries/Win64/ue4ss/Mods/ProximityVoice/config.toml"
    "../../Subnautica2/Binaries/Win64/ue4ss/Mods/ProximityVoice/config.toml"
  )
  local r p
  for r in "${rel[@]}"; do
    p="$(cd "$SCRIPT_DIR" && realpath -m "$r" 2>/dev/null || true)"
    [[ -n "$p" ]] && printf '%s\n' "$p"
  done
}

find_sn2_config() {
  local cand common
  # 1) Explicit env
  if [[ -n "${PV_CONFIG:-}" && -f "$PV_CONFIG" ]]; then
    printf '%s\n' "$PV_CONFIG"
    return 0
  fi
  # 2) Relative to this host folder (Steam + Modpack layouts)
  while IFS= read -r cand; do
    if [[ -f "$cand" ]]; then
      printf '%s\n' "$cand"
      return 0
    fi
  done < <(config_candidates_from_host)

  # 3) Scan Steam libraries + known Modpack roots
  local extras=(
    "/var/mnt/games/Modpack/Subnautica2"
    "/var/mnt/games/SteamLibrary/steamapps/common/Subnautica2"
    "/mnt/games/Modpack/Subnautica2"
    "/mnt/games/SteamLibrary/steamapps/common/Subnautica2"
  )
  local roots=()
  while IFS= read -r common; do
    roots+=("$common/Subnautica2")
  done < <(steam_library_commons | awk 'NF && !seen[$0]++')
  roots+=("${extras[@]}")

  local root
  for root in "${roots[@]}"; do
    for cand in \
      "$root/Subnautica2/Binaries/Win64/ue4ss/Mods/ProximityVoice/config.toml" \
      "$root/Binaries/Win64/ue4ss/Mods/ProximityVoice/config.toml"
    do
      if [[ -f "$cand" ]]; then
        printf '%s\n' "$cand"
        return 0
      fi
    done
  done
  return 1
}

# --- resolve config arg -------------------------------------------------------

CFG_LINUX=""
if [[ $# -gt 0 && -f "${1:-}" ]]; then
  CFG_LINUX="$(realpath -m "$1")"
  shift
elif [[ $# -gt 0 && "${1:-}" == -* ]]; then
  : # flags for the exe; detect config below
elif [[ $# -gt 0 ]]; then
  echo "Config not found: $1" >&2
  echo "Usage: $0 [/path/to/Mods/ProximityVoice/config.toml]" >&2
  exit 1
fi

if [[ -z "$CFG_LINUX" ]]; then
  if ! CFG_LINUX="$(find_sn2_config)"; then
    echo "Could not auto-detect Subnautica 2 ProximityVoice config.toml" >&2
    echo "Pass it explicitly:" >&2
    echo "  $0 /path/to/Subnautica2/.../ue4ss/Mods/ProximityVoice/config.toml" >&2
    exit 1
  fi
fi

if [[ ! -f "$EXE" ]]; then
  echo "Missing $EXE" >&2
  exit 1
fi
if ! is_pe32_plus "$EXE"; then
  echo "Host exe is not PE32+ x86-64 (wrong build?): $EXE" >&2
  file "$EXE" >&2 || true
  exit 1
fi
if [[ ! -f "$PARTNER" ]]; then
  echo "Missing $PARTNER (Discord Social SDK runtime)" >&2
  exit 1
fi
if [[ ! -f "$CFG_LINUX" ]]; then
  echo "Config not found: $CFG_LINUX" >&2
  exit 1
fi

# Force a fresh Discord browser login (deletes per-user + legacy token caches).
APP_ID="$(sed -n 's/^[[:space:]]*discord_application_id[[:space:]]*=[[:space:]]*"\?\([0-9][0-9]*\)"\?.*/\1/p' "$CFG_LINUX" | head -1)"
TOKEN_CACHE_LEGACY="$(dirname -- "$CFG_LINUX")/discord_token.cache"
# Wine maps %LOCALAPPDATA% under the prefix (Proton/Wine user).
WINEPREFIX_DEFAULT="${WINEPREFIX:-$HOME/.wine}"
TOKEN_CACHE_USER=""
if [[ -n "$APP_ID" ]]; then
  TOKEN_CACHE_USER="$WINEPREFIX_DEFAULT/drive_c/users/$USER/AppData/Local/ProximityVoice/discord_token_${APP_ID}.cache"
fi
# Also try common Proton prefix layouts when WINEPREFIX is unset by the script later.
TOKEN_CACHE_CANDIDATES=(
  ${TOKEN_CACHE_USER:+"$TOKEN_CACHE_USER"}
  "$TOKEN_CACHE_LEGACY"
  "$(dirname -- "$CFG_LINUX")/discord_token_${APP_ID:-}.cache"
)
TOKEN_CACHE="$TOKEN_CACHE_LEGACY"
for c in "${TOKEN_CACHE_CANDIDATES[@]}"; do
  [[ -n "$c" && -f "$c" ]] && TOKEN_CACHE="$c" && break
done
if [[ "${PV_FORCE_AUTH:-0}" == "1" || "${PV_FORCE_AUTH:-}" == "true" ]]; then
  for c in "${TOKEN_CACHE_CANDIDATES[@]}"; do
    [[ -n "$c" ]] && rm -f "$c"
  done
  rm -f "$SCRIPT_DIR/discord_authorize.url" \
    "$(dirname -- "$CFG_LINUX")/discord_authorize.url"
  echo "PV_FORCE_AUTH=1 — removed token cache(s); browser authorize will run."
fi

# Older MinGW hosts need libwinpthread next to the exe (Wine will not search Linux paths).
if [[ -f "$PTHREAD" ]]; then
  :
elif command -v x86_64-w64-mingw32-g++ >/dev/null 2>&1; then
  _pt="$(x86_64-w64-mingw32-g++ -print-file-name=libwinpthread-1.dll 2>/dev/null || true)"
  if [[ -n "$_pt" && -f "$_pt" ]]; then
    cp -f "$_pt" "$PTHREAD"
    echo "Copied libwinpthread-1.dll into $SCRIPT_DIR (required for Wine)."
  fi
fi

# Linux path → Wine/Z: path so the Windows exe can open config.toml
to_wine_path() {
  local linux_path="$1"
  local winebin="$2"
  local wine_dir
  wine_dir="$(dirname -- "$winebin")"
  if [[ -x "$wine_dir/winepath" ]]; then
    "$wine_dir/winepath" -w "$linux_path" 2>/dev/null && return 0
  fi
  # Fallback: Z: maps to / on Proton/Wine
  printf 'Z:%s\n' "$linux_path"
}

open_url_linux() {
  local url="$1"
  [[ -n "$url" ]] || return 1
  echo ""
  echo "======== Discord authorize URL ========"
  echo "$url"
  echo "======================================"
  echo "Paste that into a browser if nothing opens automatically."
  echo ""

  # Wine children often lack a usable desktop session; try several openers loudly.
  local opener opened=0
  for opener in \
    "${BROWSER:-}" \
    /usr/bin/xdg-open \
    xdg-open \
    /usr/bin/gio \
    gio \
    /usr/bin/firefox \
    firefox \
    /usr/bin/chromium-browser \
    chromium-browser \
    /usr/bin/google-chrome \
    google-chrome
  do
    [[ -n "$opener" ]] || continue
    if [[ "$opener" == */gio || "$opener" == "gio" ]]; then
      if command -v "${opener##*/}" >/dev/null 2>&1 || [[ -x "$opener" ]]; then
        if "$opener" open "$url" >>"$HOST_LOG" 2>&1; then
          echo "Opened via: $opener open"
          opened=1
          break
        fi
      fi
      continue
    fi
    if [[ -x "$opener" ]] || command -v "$opener" >/dev/null 2>&1; then
      if "$opener" "$url" >>"$HOST_LOG" 2>&1; then
        echo "Opened via: $opener"
        opened=1
        break
      fi
    fi
  done
  if [[ "$opened" -eq 0 ]]; then
    echo "WARNING: could not auto-open a browser — copy the URL above." | tee -a "$HOST_LOG" >&2
    return 1
  fi
  return 0
}

read_auth_url_file() {
  local f="$1"
  [[ -f "$f" ]] || return 1
  local url
  url="$(tr -d '\r\n' <"$f" | head -1)"
  [[ -n "$url" && "$url" == https://* ]] || return 1
  printf '%s\n' "$url"
}

watch_authorize_url() {
  # Poll host-written URL files and open once in the Linux browser.
  # Check both the host folder and the mod config folder (Discord writes both).
  local last=""
  local i url f
  local files=("$AUTH_URL_FILE")
  if [[ -n "${CFG_LINUX:-}" ]]; then
    files+=("$(dirname -- "$CFG_LINUX")/discord_authorize.url")
  fi
  for ((i = 0; i < 180; i++)); do
    for f in "${files[@]}"; do
      if url="$(read_auth_url_file "$f")"; then
        if [[ "$url" != "$last" ]]; then
          last="$url"
          open_url_linux "$url" || true
          return 0
        fi
      fi
    done
    sleep 0.5
  done
  echo "No discord_authorize.url yet — check $HOST_LOG (host may still be starting," >&2
  echo "or a cached token was reused so no browser login is needed)." >&2
}

WINEBIN=""
if ! WINEBIN="$(pick_wine)"; then
  echo "No 64-bit Wine/Proton found (need ELFCLASS64)." >&2
  echo "Install Proton (Steam → Tools) or wine64. Do not run ./pv_voice_host (Linux stub)." >&2
  echo "Override with: PV_WINE=/path/to/wine64 $0" >&2
  exit 1
fi

export WINEPREFIX="${WINEPREFIX:-$SCRIPT_DIR/.wine-pv}"
# Force quiet Wine unless user overrides via PV_WINEDEBUG (do not inherit dirty WINEDEBUG).
export WINEDEBUG="${PV_WINEDEBUG:--all}"
# Ensure winebrowser can find Linux helpers
export PATH="/usr/bin:/bin:${PATH:-}"
mkdir -p "$WINEPREFIX"

CFG_WIN="$(to_wine_path "$CFG_LINUX" "$WINEBIN")"

cd "$SCRIPT_DIR"
rm -f "$AUTH_URL_FILE" "$(dirname -- "$CFG_LINUX")/discord_authorize.url"

# Ensure Linux browser openers see the desktop session (Wine often strips these).
export DISPLAY="${DISPLAY:-:0}"
export WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-}"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
export DBUS_SESSION_BUS_ADDRESS="${DBUS_SESSION_BUS_ADDRESS:-unix:path=${XDG_RUNTIME_DIR}/bus}"

{
  echo "==== $(date -Iseconds) ===="
  echo "Starting Discord voice host via $WINEBIN"
  echo "  WINEBIN class: $(file -b "$WINEBIN" 2>/dev/null || echo unknown)"
  echo "  WINEPREFIX=$WINEPREFIX"
  echo "  config_linux=$CFG_LINUX"
  echo "  config_wine=$CFG_WIN"
  echo "  token_cache=$TOKEN_CACHE (exists=$([[ -f $TOKEN_CACHE ]] && echo yes || echo no))"
  echo "  DISPLAY=${DISPLAY:-} WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-}"
  if [[ -f "$TOKEN_CACHE" ]]; then
    echo "  Note: cached Discord token present — no browser page unless refresh fails."
    echo "  Force login: PV_FORCE_AUTH=1 $0"
  else
    echo "  No token cache — browser authorize URL should appear shortly."
  fi
  echo "  Complete Discord browser login if prompted. Leave this running, then start the game."
} | tee -a "$HOST_LOG"

"$WINEBIN" wineboot -u >>"$HOST_LOG" 2>&1 || true

# Capture OAuth URL + open via Linux xdg-open. winebrowser tries Browsers in order.
CAPTURE="$SCRIPT_DIR/pv_capture_url.sh"
chmod +x "$CAPTURE" 2>/dev/null || true
"$WINEBIN" reg add 'HKCU\Software\Wine\WineBrowser' /v Browsers /t REG_SZ \
  /d "${CAPTURE},/usr/bin/xdg-open,xdg-open,firefox,chromium-browser,google-chrome" /f \
  >>"$HOST_LOG" 2>&1 || true

# Optional: also register pv_url_relay as https handler (belt and suspenders).
if [[ -f "$RELAY" ]]; then
  RELAY_WIN="$(to_wine_path "$RELAY" "$WINEBIN")"
  RELAY_WIN_ESC="${RELAY_WIN//\\/\\\\}"
  "$WINEBIN" reg add 'HKCU\Software\Classes\https\shell\open\command' /ve /t REG_SZ \
    /d "\"${RELAY_WIN_ESC}\" \"%1\"" /f >>"$HOST_LOG" 2>&1 || true
  "$WINEBIN" reg add 'HKCU\Software\Classes\http\shell\open\command' /ve /t REG_SZ \
    /d "\"${RELAY_WIN_ESC}\" \"%1\"" /f >>"$HOST_LOG" 2>&1 || true
  echo "Registered URL capture (pv_capture_url.sh + pv_url_relay.exe)" | tee -a "$HOST_LOG"
fi

# Open Discord authorize URL in Linux browser as soon as the host writes it.
(
  watch_authorize_url
) &
WATCH_PID=$!
disown "$WATCH_PID" 2>/dev/null || true

cleanup() {
  kill "$WATCH_PID" 2>/dev/null || true
}
trap cleanup EXIT INT TERM

# Do not exec — keep cleanup + authorize watcher alive for the session.
set +e
"$WINEBIN" "$EXE" --config "$CFG_WIN" --backend discord "$@" 2>&1 | tee -a "$HOST_LOG"
status=${PIPESTATUS[0]}
cleanup
trap - EXIT INT TERM
exit "$status"
