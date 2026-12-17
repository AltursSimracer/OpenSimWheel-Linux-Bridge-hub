#!/usr/bin/env bash
set -e

echo "=== OpenSimWheel Linux Bridge v1.7.0 - Setup ACC (Steam Proton) ==="

BASES=(
    "$HOME/.local/share/Steam"
    "$HOME/.steam/root"
    "$HOME/.steam/steam"
    "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam"
)
for vdf in "$HOME/.local/share/Steam/steamapps/libraryfolders.vdf" "$HOME/.steam/steam/steamapps/libraryfolders.vdf"; do
    if [ -f "$vdf" ]; then
        while IFS= read -r path; do
            BASES+=("$path")
        done < <(grep -oE '"path"[[:space:]]+"[^"]+"' "$vdf" | cut -d'"' -f4)
    fi
done

PFX_ACC=""
for base in "${BASES[@]}" /run/media/*/* /run/media/*/*/SteamLibrary /mnt/* /mnt/*/SteamLibrary; do
    if [ -d "$base/steamapps/compatdata/805550/pfx" ]; then
        PFX_ACC="$base/steamapps/compatdata/805550/pfx"
        break
    fi
done

if [ -z "$PFX_ACC" ] || [ ! -d "$PFX_ACC" ]; then
    echo "Prefisso Proton ACC (805550) non trovato."
    exit 0
fi

PROTON_WINE=""
for w in \
    "$HOME/.local/share/Steam/compatibilitytools.d"/*/files/bin/wine \
    "$HOME/.local/share/Steam/steamapps/common/Proton - Experimental/files/bin/wine" \
    "$HOME/.local/share/Steam/steamapps/common"/Proton*/files/bin/wine \
    /run/media/*/*/SteamLibrary/steamapps/common/Proton*/files/bin/wine \
    /mnt/*/SteamLibrary/steamapps/common/Proton*/files/bin/wine; do
    if [ -x "$w" ]; then
        PROTON_WINE="$w"
        break
    fi
done

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
mkdir -p "$PFX_ACC/drive_c/osw_shm"

# Cerca acc_shm_sender.py nei percorsi possibili del progetto
SENDER_SRC=""
for cand in \
    "$SCRIPT_DIR/core/acc_shm_sender.py" \
    "$SCRIPT_DIR/proton_shm/acc_shm_sender.py" \
    "$SCRIPT_DIR/acc_shm_sender.py" \
    "$ROOT_DIR/python/acc_shm_sender.py" \
    "$ROOT_DIR/acc_shm_sender.py"; do
    if [ -f "$cand" ]; then
        SENDER_SRC="$cand"
        break
    fi
done

if [ -z "$SENDER_SRC" ]; then
    SENDER_SRC=$(find "$ROOT_DIR" -name "acc_shm_sender.py" 2>/dev/null | head -n 1)
fi

if [ -z "$SENDER_SRC" ]; then
    echo "[ERRORE] acc_shm_sender.py non trovato."
    exit 1
fi
cp -f "$SENDER_SRC" "$PFX_ACC/drive_c/osw_shm/acc_shm_sender.py"

if [ ! -f "$PFX_ACC/drive_c/osw_shm/python.exe" ]; then
    echo "Scaricamento Python embeddable per Proton..."
    TMP_ZIP="/tmp/python_embed_osw_$$.zip"
    curl -fsSL "https://www.python.org/ftp/python/3.11.9/python-3.11.9-embed-amd64.zip" -o "$TMP_ZIP"
    unzip -qo "$TMP_ZIP" -d "$PFX_ACC/drive_c/osw_shm/"
    rm -f "$TMP_ZIP"
fi

cat << EOSH > "$PFX_ACC/drive_c/osw_shm/start_acc_shm.sh"
#!/usr/bin/env bash
LOCKFILE="/tmp/osw_acc_shm.lock"
exec 9>"\$LOCKFILE"
flock -n 9 || exit 0

SELF_DIR="\$(cd "\$(dirname "\$0")" && pwd)"
PFX_ROOT="\$(cd "\$SELF_DIR/../.." && pwd)"
export WINEPREFIX="\$PFX_ROOT"
export WINEFSYNC=1
export WINEESYNC=1

GAME_PID=""
for _ in \$(seq 1 300); do
    GAME_PID=\$(pgrep -f "AC2-Win64-Shipping.exe" | head -n 1)
    [ -n "\$GAME_PID" ] && break
    sleep 1
done

[ -z "\$GAME_PID" ] && exit 0
sleep 3

PROTON_DIR=\$(ps aux | grep -E "proton.*Assetto Corsa Competizione|proton.*805550" | grep -v grep | grep -oE '/[^ ]+/compatibilitytools\.d/[^/]+|/[^ ]+/steamapps/common/Proton[^/]+' | head -n 1)
WINE_BIN=""
if [ -n "\$PROTON_DIR" ] && [ -x "\$PROTON_DIR/files/bin/wine" ]; then
    WINE_BIN="\$PROTON_DIR/files/bin/wine"
fi

if [ -z "\$WINE_BIN" ]; then
    WINE_EXE=\$(readlink -f "/proc/\$GAME_PID/exe" 2>/dev/null)
    CAND="\$(dirname "\$WINE_EXE")/wine"
    [ -x "\$CAND" ] && WINE_BIN="\$CAND"
fi

WINE_TO_USE="\${WINE_BIN:-$PROTON_WINE}"
if [ -x "\$WINE_TO_USE" ]; then
    pkill -9 -f "acc_shm_sender.py" 2>/dev/null || true
    exec "\$WINE_TO_USE" "C:\\\\osw_shm\\\\python.exe" "C:\\\\osw_shm\\\\acc_shm_sender.py"
fi
EOSH
chmod +x "$PFX_ACC/drive_c/osw_shm/start_acc_shm.sh"

echo "[OK] Modulo telemetria ACC (v1.7.0) configurato correttamente!"
echo "Prefisso ACC : $PFX_ACC"
