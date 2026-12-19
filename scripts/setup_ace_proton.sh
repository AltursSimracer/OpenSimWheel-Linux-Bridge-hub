#!/usr/bin/env bash
set -e

PFX_DIR=""
for base in "$HOME/.local/share/Steam" "$HOME/.steam/root" /run/media/*/*/SteamLibrary /run/media/*/* /mnt/*/*/SteamLibrary /mnt/*/*; do
    if [ -d "$base/steamapps/compatdata/3058630/pfx" ]; then
        PFX_DIR="$base/steamapps/compatdata/3058630"
        break
    fi
done

if [ -z "$PFX_DIR" ]; then
    echo "[SKIP] Prefisso Steam per Assetto Corsa EVO (3058630) non trovato."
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
SENDER_SRC=$(find "$ROOT_DIR" -name "ace_shm_sender.py" 2>/dev/null | head -n 1)
[ -n "$SENDER_SRC" ] && cp -f "$SENDER_SRC" "$SHM_DIR/ace_shm_sender.py"

cat << 'SHMEOF' > "$SHM_DIR/start_ace_shm.sh"
#!/usr/bin/env bash
SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
PFX_ROOT="$(cd "$SELF_DIR/../.." && pwd)"
export WINEPREFIX="$PFX_ROOT"
export STEAM_COMPAT_DATA_PATH="$(dirname "$PFX_ROOT")"
export STEAM_COMPAT_CLIENT_INSTALL_PATH="$HOME/.local/share/Steam"
export WINEFSYNC=1
export WINEESYNC=1

GAME_PID=""
for _ in $(seq 1 300); do
    GAME_PID=$(pgrep -f "AssettoCorsaEVO" | head -n 1)
    [ -n "$GAME_PID" ] && break
    sleep 1
done

[ -z "$GAME_PID" ] && exit 0
sleep 8

WINE_BIN="/run/media/alex/Steam_Race/SteamLibrary/steamapps/common/Proton - Experimental/files/bin/wine"
if [ ! -x "$WINE_BIN" ]; then
    PROTON_DIR=$(ps -eo args | sed -n 's|.* \(\/.*\/Proton[^/]*\)/proton waitforexitandrun.*|\1|p' | head -n 1)
    WINE_BIN="$PROTON_DIR/files/bin/wine"
fi

if [ -x "$WINE_BIN" ]; then
    pkill -9 -f "ace_shm_sender.py" 2>/dev/null || true
    rm -f "$SELF_DIR"/stop*.flag
    nohup "$WINE_BIN" "C:\osw_shm\python.exe" "C:\osw_shm\ace_shm_sender.py" >/dev/null 2>&1 &
fi
SHMEOF
chmod +x "$SHM_DIR/start_ace_shm.sh"
echo "[OK] Assetto Corsa EVO (3058630): configurato in $SHM_DIR"
