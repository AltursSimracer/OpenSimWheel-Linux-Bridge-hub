#!/usr/bin/env bash
# Singleton lock per evitare istanze multiple
LOCKFILE="/tmp/osw_lmu_shm.lock"
exec 9>"$LOCKFILE"
flock -n 9 || exit 0

SELF_DIR="$(cd "$(dirname "$0")" && pwd)"
# Supporta sia l'esecuzione da pfx/drive_c/osw_shm sia da scripts/
if [[ "$SELF_DIR" == *"/drive_c/osw_shm"* ]]; then
    PFX_ROOT="$(cd "$SELF_DIR/../.." && pwd)"
else
    PFX_ROOT="/run/media/alex/Steam_Race/SteamLibrary/steamapps/compatdata/2399420/pfx"
fi
export WINEPREFIX="$PFX_ROOT"
export STEAM_COMPAT_DATA_PATH="$(dirname "$PFX_ROOT")"
export STEAM_COMPAT_CLIENT_INSTALL_PATH="$HOME/.local/share/Steam"
export WINEFSYNC=1
export WINEESYNC=1

GAME_PID=""
# Attende fino a 300s che sia effettivamente partito l'eseguibile di Le Mans Ultimate
for _ in $(seq 1 300); do
    GAME_PID=$(pgrep -f "Le Mans Ultimate.exe" | head -n 1)
    [ -n "$GAME_PID" ] && break
    sleep 1
done

[ -z "$GAME_PID" ] && exit 0

# Attende 3 secondi per lasciare stabilizzare l'avvio grafico del gioco
sleep 3

# 1. Estrae il percorso di Proton / GE-Proton dal processo parent di LMU (compatibile pressure-vessel)
WINE_EXE=$(readlink -f "/proc/$GAME_PID/exe" 2>/dev/null)
WINE_BIN="$(dirname "$WINE_EXE")/wine"
if [ ! -x "$WINE_BIN" ]; then
    PROTON_DIR=$(ps -eo args | sed -n 's|.* \(/.*\)/proton waitforexitandrun.*|\1|p' | head -n 1)
    WINE_BIN="$PROTON_DIR/files/bin/wine"
fi

if [ -x "$WINE_BIN" ]; then
    pkill -9 -f "lmu_shm_sender.py" 2>/dev/null || true
    exec "$WINE_BIN" "C:\osw_shm\python.exe" "C:\osw_shm\lmu_shm_sender.py"
fi


