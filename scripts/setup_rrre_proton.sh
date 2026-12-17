#!/usr/bin/env bash
set -e

PFX_DIR=""
for base in "$HOME/.local/share/Steam" "$HOME/.steam/root" /run/media/*/*/SteamLibrary /run/media/*/* /mnt/*/*/SteamLibrary /mnt/*/*; do
    if [ -d "$base/steamapps/compatdata/211500/pfx" ]; then
        PFX_DIR="$base/steamapps/compatdata/211500"
        break
    fi
done

if [ -z "$PFX_DIR" ]; then
    echo "[SKIP] Prefisso Steam per RaceRoom (211500) non trovato."
    exit 0
fi

SHM_DIR="$PFX_DIR/pfx/drive_c/osw_shm"
mkdir -p "$SHM_DIR"

if [ ! -f "$SHM_DIR/python.exe" ]; then
    for ref in /run/media/*/*/SteamLibrary/steamapps/compatdata/*/pfx/drive_c/osw_shm "$HOME/.local/share/Steam/steamapps/compatdata"/*/pfx/drive_c/osw_shm; do
        if [ -f "$ref/python.exe" ] && [ -f "$ref/python311.dll" ]; then
            cp -f "$ref"/*.exe "$ref"/*.dll "$ref"/*.pyd "$ref"/*.zip "$ref"/python311._pth "$SHM_DIR/" 2>/dev/null || true
            break
        fi
    done
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
SENDER_SRC=$(find "$ROOT_DIR" -name "rrre_shm_sender.py" 2>/dev/null | head -n 1)
[ -n "$SENDER_SRC" ] && cp -f "$SENDER_SRC" "$SHM_DIR/rrre_shm_sender.py"

cat << 'SHMEOF' > "$SHM_DIR/start_rrre_shm.sh"
#!/usr/bin/env bash
LOCKFILE="/tmp/osw_start_rrre_shm.lock"
exec 9>"$LOCKFILE"
flock -n 9 || exit 0

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
PFX_ROOT="$(cd "$SELF_DIR/../.." && pwd)"
export WINEPREFIX="$PFX_ROOT"
export STEAM_COMPAT_DATA_PATH="$(dirname "$PFX_ROOT")"
export STEAM_COMPAT_CLIENT_INSTALL_PATH="$HOME/.local/share/Steam"
export WINEFSYNC=1
export WINEESYNC=1

GAME_PID=""
for _ in $(seq 1 300); do
    GAME_PID=$(pgrep -f "RRRE64.exe|RRRE.exe" | head -n 1)
    [ -n "$GAME_PID" ] && break
    sleep 1
done

[ -z "$GAME_PID" ] && exit 0
sleep 3

WINE_EXE=$(readlink -f "/proc/$GAME_PID/exe" 2>/dev/null)
WINE_BIN="$(dirname "$WINE_EXE")/wine"
if [ ! -x "$WINE_BIN" ]; then
    PROTON_DIR=$(ps -eo args | sed -n 's|.* \(/.*\)/proton waitforexitandrun.*|\1|p' | head -n 1)
    WINE_BIN="$PROTON_DIR/files/bin/wine"
fi

if [ -x "$WINE_BIN" ]; then
    pkill -9 -f "rrre_shm_sender.py" 2>/dev/null || true
    exec "$WINE_BIN" "C:\osw_shm\python.exe" "C:\osw_shm\rrre_shm_sender.py"
fi
SHMEOF
chmod +x "$SHM_DIR/start_rrre_shm.sh"
echo "[OK] RaceRoom (211500): configurato in $SHM_DIR"
