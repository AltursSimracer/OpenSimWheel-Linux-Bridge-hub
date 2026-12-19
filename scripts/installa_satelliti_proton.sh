#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
SAT_DIR="$ROOT_DIR/build/satellites"

find_proton_pfx() {
    local appid="$1"
    local -a bases=(
        "$HOME/.local/share/Steam"
        "$HOME/.steam/root"
        "$HOME/.steam/steam"
        "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam"
    )
    for vdf in "$HOME/.local/share/Steam/steamapps/libraryfolders.vdf" "$HOME/.steam/steam/steamapps/libraryfolders.vdf"; do
        if [ -f "$vdf" ]; then
            while IFS= read -r path; do
                bases+=("$path")
            done < <(grep -oE "\"path\"[[:space:]]+\"[^\"]+\"" "$vdf" | cut -d"\"" -f4)
        fi
    done

    for base in "${bases[@]}" /run/media/*/* /run/media/*/*/SteamLibrary /mnt/* /mnt/*/SteamLibrary; do
        if [ -d "$base/steamapps/compatdata/${appid}/pfx" ]; then
            printf "%s" "$base/steamapps/compatdata/${appid}/pfx"
            return 0
        fi
    done
    return 1
}

install_sat() {
    local label="$1"
    local appid="$2"
    local exe_name="$3"
    local start_script="$4"
    local extra_arg="${5:-}"

    local pfx
    if ! pfx="$(find_proton_pfx "$appid")"; then
        echo "[SKIP] $label ($appid): prefisso Proton non trovato."
        return 0
    fi

    local src_exe="$SAT_DIR/$exe_name"
    if [ ! -f "$src_exe" ]; then
        echo "[WARN] $src_exe non trovato: compila prima il progetto."
        return 0
    fi

    local dest_dir="$pfx/drive_c/osw_shm"
    mkdir -p "$dest_dir"
    cp -f "$src_exe" "$dest_dir/$exe_name"

    local ge_wine
    ge_wine=$(find "$HOME/.local/share/Steam/compatibilitytools.d" "$HOME/.steam/root/compatibilitytools.d" \
        -maxdepth 4 -path "*/files/bin/wine" 2>/dev/null | sort -r | head -n 1 || true)
    [ -z "$ge_wine" ] && ge_wine="$(command -v wine || true)"

    cat << EOS > "$dest_dir/$start_script"
#!/usr/bin/env bash
rm -f "$dest_dir/stop.flag"
pkill -9 -f "$exe_name" 2>/dev/null || true
WINEPREFIX="$pfx" WINEFSYNC=1 WINEESYNC=1 "${ge_wine:-wine}" "C:\\osw_shm\\$exe_name" $extra_arg >/dev/null 2>&1 &
EOS
    chmod +x "$dest_dir/$start_script"
    echo "[OK] $label -> installato $exe_name in $dest_dir"
}

install_sat "Le Mans Ultimate"           "2399420" "lmu_shm_sender.exe"   "start_lmu_shm.sh"
install_sat "Assetto Corsa Competizione" "805550"  "acc_shm_sender.exe"   "start_acc_shm.sh"
install_sat "Assetto Corsa"              "244210"  "ac_shm_sender.exe"    "start_ac_shm.sh"   "9003"
install_sat "Assetto Corsa EVO"          "3058630" "acevo_shm_sender.exe" "start_ace_shm.sh"  "9005"
install_sat "RaceRoom Racing Experience" "211500"  "rrre_shm_sender.exe"  "start_rrre_shm.sh"
install_sat "rFactor 2"                  "365960"  "rf2_shm_sender.exe"   "start_rf2_shm.sh"  "9009"
install_sat "Project Motor Racing"       "299970"  "pmr_udp_sender.exe"   "start_pmr_udp.sh"  "7577 127.0.0.1 7576"
