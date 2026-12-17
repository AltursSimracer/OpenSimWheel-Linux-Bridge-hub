#!/usr/bin/env bash
# Watcher continuo: resta attivo finche l'Hub e aperto e aggancia automaticamente
# LMU, ACC, AC, AC EVO e RaceRoom anche quando cambi gioco senza chiudere l'Hub.

LOCKFILE="/tmp/osw_proton_watcher.lock"
exec 9>"$LOCKFILE"
flock -n 9 || exit 0

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

find_pfx() {
    local appid="$1"
    for base in \
        "$HOME/.local/share/Steam" \
        "$HOME/.steam/steam" \
        /run/media/*/*/SteamLibrary \
        /run/media/*/* \
        /mnt/*/SteamLibrary; do
        if [ -d "$base/steamapps/compatdata/$appid/pfx" ]; then
            echo "$base/steamapps/compatdata/$appid/pfx"
            return 0
        fi
    done
    return 1
}

find_wine_for_pid() {
    local gpid="$1"
    local wexe
    wexe=$(readlink -f "/proc/$gpid/exe" 2>/dev/null)
    if [ -n "$wexe" ] && [ -x "$(dirname "$wexe")/wine" ]; then
        echo "$(dirname "$wexe")/wine"
        return 0
    fi
    local pdir
    pdir=$(ps -eo args | tr -d "'" | sed -n 's|.* \(/[^ ]*/Proton[^/]*\)/proton waitforexitandrun.*|\1|p' | head -n 1)
    if [ -n "$pdir" ] && [ -x "$pdir/files/bin/wine" ]; then
        echo "$pdir/files/bin/wine"
        return 0
    fi
    return 1
}

ensure_embed_python() {
    local pfx="$1"
    mkdir -p "$pfx/drive_c/osw_shm"
    if [ ! -f "$pfx/drive_c/osw_shm/python.exe" ]; then
        local local_zip
        local_zip=$(find "$HOME" /tmp -maxdepth 3 -name "python-3.11*-embed-amd64.zip" 2>/dev/null | head -n 1)
        if [ -n "$local_zip" ] && [ -f "$local_zip" ]; then
            unzip -qo "$local_zip" -d "$pfx/drive_c/osw_shm/"
        elif command -v curl >/dev/null 2>&1; then
            local tmp_z="/tmp/osw_py_embed_$$.zip"
            curl -fsSL "https://www.python.org/ftp/python/3.11.9/python-3.11.9-embed-amd64.zip" -o "$tmp_z" 2>/dev/null && \
                unzip -qo "$tmp_z" -d "$pfx/drive_c/osw_shm/"
            rm -f "$tmp_z"
        fi
    fi
}

launch_sender() {
    local appid="$1"
    local proc_pat="$2"
    local sender_py="$3"

    local gpid
    gpid=$(pgrep -f "$proc_pat" | head -n 1)
    [ -z "$gpid" ] && return 0

    # Se il sender per questo gioco e gia attivo, non fare nulla
    if pgrep -f "$sender_py" >/dev/null 2>&1; then
        return 0
    fi

    local pfx
    pfx=$(find_pfx "$appid") || return 0
    ensure_embed_python "$pfx"
    [ ! -f "$pfx/drive_c/osw_shm/python.exe" ] && return 0
    [ ! -f "$SCRIPT_DIR/proton_shm/$sender_py" ] && return 0

    rm -f "$pfx/drive_c/osw_shm/stop.flag" 2>/dev/null || true
    cp -f "$SCRIPT_DIR/proton_shm/$sender_py" "$pfx/drive_c/osw_shm/$sender_py"

    sleep 3
    local wbin
    wbin=$(find_wine_for_pid "$gpid") || return 0

    WINEPREFIX="$pfx" \
    STEAM_COMPAT_DATA_PATH="$(dirname "$pfx")" \
    STEAM_COMPAT_CLIENT_INSTALL_PATH="$HOME/.local/share/Steam" \
    WINEFSYNC=1 WINEESYNC=1 \
    setsid -f "$wbin" "C:\\osw_shm\\python.exe" "C:\\osw_shm\\$sender_py" >/dev/null 2>&1
}

while pgrep -x "osw_hub_gui" >/dev/null 2>&1; do
    launch_sender "2399420" "Le Mans Ultimate.exe" "lmu_shm_sender.py"
    launch_sender "805550"  "AC2-Win64-Shipping.exe" "acc_shm_sender.py"
    launch_sender "3058630" "AssettoCorsaEVO.exe"    "ace_shm_sender.py"
    launch_sender "244210"  "acs.exe"                "ac_shm_sender.py|r3e_shm_sender.py|rf2_mem_reader.py"
    launch_sender "211500"  "RRRE"                   "r3e_shm_sender.py|rf2_mem_reader.py"
    if pgrep -f "rFactor2.exe" >/dev/null 2>&1 && ! pgrep -f "rf2_mem_reader.py" >/dev/null 2>&1; then
        nohup python3 "$SCRIPT_DIR/proton_shm/rf2_mem_reader.py" >/dev/null 2>&1 &
    fi
    sleep 2
done

# Alla chiusura dell'Hub arresta in modo pulito eventuali sender attivi
pkill -f "lmu_shm_sender.py|acc_shm_sender.py|ace_shm_sender.py|ac_shm_sender.py|r3e_shm_sender.py|rf2_mem_reader.py" 2>/dev/null || true
