#!/usr/bin/env bash
set -euo pipefail

INSTALL_DIR="${HOME}/.local/share/OpenSimWheel"
BIN_DIR="${HOME}/.local/bin"
DESKTOP_DIR="${HOME}/.local/share/applications"

echo "=== Installazione Universale OpenSimWheel Pit-Wall Hub ==="

install_deps() {
    if command -v cmake >/dev/null 2>&1 && command -v g++ >/dev/null 2>&1 && pkg-config --exists glfw3 gl 2>/dev/null; then
        echo "[OK] Dipendenze di compilazione gia presenti."
        return 0
    fi

    if [ ! -f /etc/os-release ]; then
        return 0
    fi
    # shellcheck disable=SC1091
    . /etc/os-release
    DISTRO_ID="${ID:-unknown}"
    DISTRO_LIKE="${ID_LIKE:-}"

    echo "[INFO] Rilevato sistema: ${PRETTY_NAME:-$DISTRO_ID}"

    case " ${DISTRO_ID} ${DISTRO_LIKE} " in
        *" fedora "*|*" nobara "*|*" rhel "*)
            echo "[INFO] Installazione dipendenze tramite DNF (Fedora / Nobara)..."
            sudo dnf install -y cmake gcc-c++ glfw-devel mesa-libGL-devel pkgconf-pkg-config python3
            ;;
        *" ubuntu "*|*" debian "*|*" linuxmint "*|*" pop "*)
            echo "[INFO] Installazione dipendenze tramite APT (Ubuntu / Debian)..."
            sudo apt-get update
            sudo apt-get install -y build-essential cmake libglfw3-dev libgl1-mesa-dev pkg-config python3
            ;;
        *" arch "*|*" manjaro "*|*" endeavouros "*|*" cachyos "*)
            echo "[INFO] Installazione dipendenze tramite Pacman (Arch / Manjaro)..."
            sudo pacman -Sy --needed --noconfirm base-devel cmake glfw mesa pkgconf python
            ;;
        *" opensuse "*|*" suse "*)
            echo "[INFO] Installazione dipendenze tramite Zypper (openSUSE)..."
            sudo zypper install -y cmake gcc-c++ glfw-devel Mesa-libGL-devel pkg-config python3
            ;;
        *" steamos "*|*" bazzite "*)
            echo "[INFO] Sistema immutabile rilevato (${DISTRO_ID}): uso librerie integrate nel pacchetto."
            ;;
        *)
            echo "[AVVISO] Distribuzione non riconosciuta automaticamente: assicurati di avere cmake, g++, glfw3 e OpenGL."
            ;;
    esac
}

# 1. Se siamo in un pacchetto Release gia compilato, usa i binari pronti; altrimenti compila da sorgente
BIN_BRIDGE=""
BIN_GUI=""
BIN_FFB=""

if [ -f "./bin/osw_bridge" ]; then
    echo "[OK] Rilevato pacchetto precompilato Release."
    BIN_BRIDGE="./bin/osw_bridge"
    [ -f "./bin/osw_hub_gui" ] && BIN_GUI="./bin/osw_hub_gui"
    [ -f "./bin/osw_ffb_gui" ] && BIN_FFB="./bin/osw_ffb_gui"
else
    install_deps
    echo "[INFO] Compilazione ottimizzata Release (C++20)..."
    cmake -B build -DCMAKE_BUILD_TYPE=Release -DENABLE_SANITIZERS=OFF
    cmake --build build --parallel
    BIN_BRIDGE="build/osw_bridge"
    [ -f "build/osw_hub_gui" ] && BIN_GUI="build/osw_hub_gui"
    [ -f "build/osw_ffb_gui" ] && BIN_FFB="build/osw_ffb_gui"
fi

# 2. Copia eseguibili, eventuali librerie bundled, dashboard web e script Proton
mkdir -p "${INSTALL_DIR}" "${BIN_DIR}" "${DESKTOP_DIR}"
FFB_ICON_NAME="opensimwheel-ffb"
# Rimuove ogni vecchio file .desktop nel menu e sulla Scrivania per evitare doppie icone
rm -f "${DESKTOP_DIR}"/*opensimwheel*.desktop "${DESKTOP_DIR}"/*OpenSimWheel*.desktop "${DESKTOP_DIR}"/*osw_*.desktop "${DESKTOP_DIR}"/*FFB_Control*.desktop \
      "${HOME}/Desktop"/*OpenSimWheel*.desktop "${HOME}/Desktop"/*opensimwheel*.desktop \
      "${HOME}/Scrivania"/*OpenSimWheel*.desktop "${HOME}/Scrivania"/*opensimwheel*.desktop 2>/dev/null || true
cp -f "${BIN_BRIDGE}" "${INSTALL_DIR}/osw_bridge"
chmod +x "${INSTALL_DIR}/osw_bridge"

if [ -n "${BIN_GUI}" ] && [ -f "${BIN_GUI}" ]; then
    cp -f "${BIN_GUI}" "${INSTALL_DIR}/osw_hub_gui"
    chmod +x "${INSTALL_DIR}/osw_hub_gui"
fi

if [ -n "${BIN_FFB}" ] && [ -f "${BIN_FFB}" ]; then
    cp -f "${BIN_FFB}" "${INSTALL_DIR}/osw_ffb_gui"
    chmod +x "${INSTALL_DIR}/osw_ffb_gui"
fi

if [ -d "./lib" ]; then
    rm -rf "${INSTALL_DIR}/lib"
    cp -r ./lib "${INSTALL_DIR}/lib"
fi

rm -rf "${INSTALL_DIR}/web" "${INSTALL_DIR}/scripts" "${INSTALL_DIR}/assets"
[ -d assets ] && cp -r assets "${INSTALL_DIR}/assets"
cp -r web "${INSTALL_DIR}/web"
cp -r scripts "${INSTALL_DIR}/scripts"

if [ ! -f "${INSTALL_DIR}/config.ini" ] && [ -f config.ini ]; then
    cp config.ini "${INSTALL_DIR}/config.ini"
fi

# 3. Wrapper di avvio portabile (usa ./lib se presente, ideale per SteamOS / Bazzite / distro diverse)
cat << WRAP > "${INSTALL_DIR}/launch_gui.sh"
#!/usr/bin/env bash
cd "${INSTALL_DIR}"
if [ -d "${INSTALL_DIR}/lib" ]; then
    export LD_LIBRARY_PATH="${INSTALL_DIR}/lib:\${LD_LIBRARY_PATH:-}"
fi
exec "${INSTALL_DIR}/osw_hub_gui" "\$@"
WRAP
chmod +x "${INSTALL_DIR}/launch_gui.sh"

ln -sf "${INSTALL_DIR}/osw_bridge" "${BIN_DIR}/osw_bridge"
if [ -f "${INSTALL_DIR}/osw_hub_gui" ]; then
    ln -sf "${INSTALL_DIR}/launch_gui.sh" "${BIN_DIR}/osw_hub_gui"
fi

if [ -f "${INSTALL_DIR}/osw_ffb_gui" ]; then
    cat << WRAPFFB > "${INSTALL_DIR}/launch_ffb.sh"
#!/usr/bin/env bash
cd "${INSTALL_DIR}"
if [ -d "${INSTALL_DIR}/lib" ]; then
    export LD_LIBRARY_PATH="${INSTALL_DIR}/lib:\${LD_LIBRARY_PATH:-}"
fi
exec "${INSTALL_DIR}/osw_ffb_gui" "\$@"
WRAPFFB
    chmod +x "${INSTALL_DIR}/launch_ffb.sh"
    ln -sf "${INSTALL_DIR}/launch_ffb.sh" "${BIN_DIR}/osw_ffb_gui"

    cat << DESKTOPFFB > "${DESKTOP_DIR}/opensimwheel-ffb.desktop"
[Desktop Entry]
Type=Application
Name=OpenSimWheel FFB Control Hub
StartupWMClass=opensimwheel-ffb
Comment=Calibrazione Direct Drive e Controllo Force Feedback Linux PIDFF
Exec=${INSTALL_DIR}/launch_ffb.sh
Icon=${FFB_ICON_NAME}
Terminal=false
Categories=Game;
DESKTOPFFB
    chmod +x "${DESKTOP_DIR}/opensimwheel-ffb.desktop"
fi

# 4. Installazione Icone Standard Hicolor + Menu Giochi + Scrivania (Desktop)
ICON_PNG_DIR="${HOME}/.local/share/icons/hicolor/256x256/apps"
ICON_SVG_DIR="${HOME}/.local/share/icons/hicolor/scalable/apps"
mkdir -p "${ICON_PNG_DIR}" "${ICON_SVG_DIR}"

cp -f "${INSTALL_DIR}/assets/opensimwheel_hub_icon.png" "${ICON_PNG_DIR}/opensimwheel-hub.png"
if [ -f "${INSTALL_DIR}/assets/osw_ffb_icon.svg" ]; then
    cp -f "${INSTALL_DIR}/assets/osw_ffb_icon.svg" "${ICON_SVG_DIR}/opensimwheel-ffb.svg"
    else
    cp -f "${INSTALL_DIR}/assets/opensimwheel_hub_icon.png" "${ICON_PNG_DIR}/opensimwheel-ffb.png"
    fi
gtk-update-icon-cache -f -t "${HOME}/.local/share/icons/hicolor" 2>/dev/null || true

user_desktop_dir=""
if command -v xdg-user-dir >/dev/null 2>&1; then
    user_desktop_dir="$(xdg-user-dir DESKTOP 2>/dev/null || true)"
fi
if [ -z "${user_desktop_dir}" ] || [ "${user_desktop_dir}" = "${HOME}" ]; then
    if [ -d "${HOME}/Scrivania" ]; then
        user_desktop_dir="${HOME}/Scrivania"
    elif [ -d "${HOME}/Desktop" ]; then
        user_desktop_dir="${HOME}/Desktop"
    fi
fi

# 4b. Icona Applicazioni Desktop (Categoria Giochi)
cat << DESKTOP > "${DESKTOP_DIR}/opensimwheel-hub.desktop"
[Desktop Entry]
Type=Application
Name=OpenSimWheel Pit-Wall Hub
StartupWMClass=osw_hub_gui
Comment=Router telemetrico C++20 per volanti USB HID e Dashboard Web
Exec=${INSTALL_DIR}/launch_gui.sh
Icon=opensimwheel-hub
Terminal=false
Categories=Game;
DESKTOP
chmod +x "${DESKTOP_DIR}/opensimwheel-hub.desktop"

# 5. Regole udev per accesso USB HID senza permessi di root
if ls scripts/udev/*.rules >/dev/null 2>&1 && [ -w /etc/udev/rules.d ] || command -v sudo >/dev/null 2>&1; then
    bash "${INSTALL_DIR}/scripts/smart_udev_sniffer.sh"
    else
        echo "[AVVISO] Impossibile scrivere in /etc/udev/rules.d (filesystem read-only). Puoi avviare con sudo se necessario."
    fi

# 5b. Permesso automatico Kernel Memory Guard (0 solo mentre l'Hub e aperto -> 1 alla chiusura e allo spegnimento)
echo ""
if [ ! -t 0 ] && command -v kdialog >/dev/null 2>&1; then
    if kdialog --title "OpenSimWheel Pit-Wall Hub" --yesno "Vuoi abilitare la lettura telemetria Steam/Proton automatica?\n(Attiva solo mentre l'Hub e aperto, torna protetta a 1 alla chiusura)"; then
        ans_ptrace="S"
    else
        ans_ptrace="n"
    fi
elif [ ! -t 0 ] && command -v zenity >/dev/null 2>&1; then
    if zenity --question --title="OpenSimWheel Pit-Wall Hub" --text="Vuoi abilitare la lettura telemetria Steam/Proton automatica?\n(Attiva solo mentre l'Hub e aperto, torna protetta a 1 alla chiusura)"; then
        ans_ptrace="S"
    else
        ans_ptrace="n"
    fi
else
    read -r -p "Vuoi abilitare la lettura telemetria Steam/Proton automatica (0 ad Hub aperto, 1 alla chiusura)? [S/n]: " ans_ptrace
fi
ans_ptrace="${ans_ptrace:-S}"
if [[ "${ans_ptrace}" =~ ^[SsYy]$ ]] && command -v sudo >/dev/null 2>&1; then
    SYSCTL_BIN="$(command -v sysctl || echo /usr/sbin/sysctl)"
    TMP_SUDO="$(mktemp)"
    cat << SUDOEOF > "${TMP_SUDO}"
${USER} ALL=(root) NOPASSWD: ${SYSCTL_BIN} -w kernel.yama.ptrace_scope=0, ${SYSCTL_BIN} -w kernel.yama.ptrace_scope=1, /sbin/sysctl -w kernel.yama.ptrace_scope=0, /sbin/sysctl -w kernel.yama.ptrace_scope=1, /usr/sbin/sysctl -w kernel.yama.ptrace_scope=0, /usr/sbin/sysctl -w kernel.yama.ptrace_scope=1
SUDOEOF
    chmod 0440 "${TMP_SUDO}"
    if sudo visudo -cf "${TMP_SUDO}" >/dev/null 2>&1; then
        sudo install -m 0440 "${TMP_SUDO}" /etc/sudoers.d/opensimwheel-ptrace
    fi
    rm -f "${TMP_SUDO}"

    sudo tee /etc/systemd/system/opensimwheel-ptrace-guard.service >/dev/null << SVC
[Unit]
Description=OpenSimWheel Kernel Memory Guard (ripristina ptrace_scope=1 allo spegnimento)
DefaultDependencies=no
Before=shutdown.target reboot.target halt.target

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=${SYSCTL_BIN} -w kernel.yama.ptrace_scope=1
ExecStop=${SYSCTL_BIN} -w kernel.yama.ptrace_scope=1

[Install]
WantedBy=multi-user.target
SVC
    sudo systemctl daemon-reload
    sudo systemctl enable --now opensimwheel-ptrace-guard.service
    echo "[OK] Attivato: ptrace_scope passa a 0 quando apri l'Hub e torna subito a 1 quando lo chiudi."
else
    sudo rm -f /etc/sudoers.d/opensimwheel-ptrace
    sudo systemctl disable --now opensimwheel-ptrace-guard.service 2>/dev/null || true
    sudo sysctl -w kernel.yama.ptrace_scope=1 >/dev/null 2>&1 || true
    echo "[INFO] Lettura memoria lasciata in modalita standard (ptrace_scope=1)."
fi

echo ""
cat << WRAPSTUDIO > "${INSTALL_DIR}/launch_dash_studio.sh"
#!/usr/bin/env bash
cd "${INSTALL_DIR}"
if ! python3 -c "import socket; s=socket.socket(); s.settimeout(0.2); s.connect(('127.0.0.1', 8080)); s.close()" 2>/dev/null; then
    setsid -f python3 "${INSTALL_DIR}/scripts/dash_studio_standalone.py" >/dev/null 2>&1
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        python3 -c "import socket; s=socket.socket(); s.settimeout(0.1); s.connect(('127.0.0.1', 8080)); s.close()" 2>/dev/null && break
        sleep 0.15
    done
fi
xdg-open "http://127.0.0.1:8080/studio" >/dev/null 2>&1 || true
WRAPSTUDIO
chmod +x "${INSTALL_DIR}/launch_dash_studio.sh"

# 2. Copia icone PNG anche per Console Hub e Dash Studio in Hicolor
[ -f "${INSTALL_DIR}/assets/opensimwheel_console_icon.png" ] && cp -f "${INSTALL_DIR}/assets/opensimwheel_console_icon.png" "${ICON_PNG_DIR}/opensimwheel-console.png"
[ -f "${INSTALL_DIR}/assets/dash_studio_icon.png" ] && cp -f "${INSTALL_DIR}/assets/dash_studio_icon.png" "${ICON_PNG_DIR}/opensimwheel-dash-studio.png"
gtk-update-icon-cache -f -t "${HOME}/.local/share/icons/hicolor" 2>/dev/null || true

# 3. Crea .desktop dedicati per Console Hub e Dash Studio nel menu Giochi
rm -f "${INSTALL_DIR}/OpenSimWheel-Console-Hub-BETA-Linux-x86_64.AppImage"
ln -sf "${INSTALL_DIR}/osw_hub_gui" "${INSTALL_DIR}/osw_console_gui"
cat << WRAPCON > "${INSTALL_DIR}/launch_console.sh"
#!/usr/bin/env bash
cd "${INSTALL_DIR}"
if [ -d "${INSTALL_DIR}/lib" ]; then
    export LD_LIBRARY_PATH="${INSTALL_DIR}/lib:\${LD_LIBRARY_PATH:-}"
fi
exec "${INSTALL_DIR}/osw_console_gui" --console "\$@"
WRAPCON
chmod +x "${INSTALL_DIR}/launch_console.sh"
ln -sf "${INSTALL_DIR}/launch_console.sh" "${BIN_DIR}/osw_console_gui"
cat << DESKTOPCON > "${DESKTOP_DIR}/opensimwheel-console.desktop"
[Desktop Entry]
Type=Application
Name=OpenSimWheel Console Hub
StartupWMClass=osw_console_gui
Comment=Telemetria PS4/PS5 (GT7), Xbox (Forza) e F1 Console
Exec=${INSTALL_DIR}/launch_console.sh
Icon=opensimwheel-console
Terminal=false
Categories=Game;
DESKTOPCON
chmod +x "${DESKTOP_DIR}/opensimwheel-console.desktop"

cat << DESKTOPSTU > "${DESKTOP_DIR}/opensimwheel-dash-studio.desktop"
[Desktop Entry]
Type=Application
Name=OpenSimWheel Dash Studio
Comment=Editor Visuale Dashboard Sim-Racing (42 Widget)
Exec=${INSTALL_DIR}/launch_dash_studio.sh
Icon=opensimwheel-dash-studio
Terminal=false
Categories=Game;
DESKTOPSTU
chmod +x "${DESKTOP_DIR}/opensimwheel-dash-studio.desktop"

# Copia collegamenti anche sulla Scrivania (Desktop) con permessi di esecuzione
if [ -n "${user_desktop_dir}" ] && [ -d "${user_desktop_dir}" ]; then
    cp -f "${DESKTOP_DIR}/opensimwheel-hub.desktop" "${user_desktop_dir}/opensimwheel-hub.desktop"
    chmod +x "${user_desktop_dir}/opensimwheel-hub.desktop"
    for dfile in opensimwheel-ffb.desktop opensimwheel-console.desktop opensimwheel-dash-studio.desktop; do
        if [ -f "${DESKTOP_DIR}/${dfile}" ]; then
            cp -f "${DESKTOP_DIR}/${dfile}" "${user_desktop_dir}/${dfile}"
            chmod +x "${user_desktop_dir}/${dfile}"
            command -v gio >/dev/null 2>&1 && gio set "${user_desktop_dir}/${dfile}" metadata::trusted true 2>/dev/null || true
        fi
    done
    if command -v gio >/dev/null 2>&1; then
        gio set "${user_desktop_dir}/opensimwheel-hub.desktop" metadata::trusted true 2>/dev/null || true
        gio set "${user_desktop_dir}/opensimwheel-ffb.desktop" metadata::trusted true 2>/dev/null || true
    fi
    echo "[OK] Collegamenti creati anche sulla Scrivania: ${user_desktop_dir}"
fi

# Pulizia eventuali vecchie voci menu duplicate
rm -f "${DESKTOP_DIR}/Installa_OpenSimWheel.desktop" "${DESKTOP_DIR}/Installa_FFB_Control.desktop" "${DESKTOP_DIR}/opensimwheel.desktop"
update-desktop-database "${DESKTOP_DIR}" 2>/dev/null || true

echo "=== Installazione completata con successo! ==="
echo "Avvia dal menu Applicazioni ('OpenSimWheel Pit-Wall Hub') oppure da terminale con: osw_hub_gui"
