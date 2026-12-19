#!/usr/bin/env bash
set -euo pipefail

APP_NAME="opensimwheel-hub"
INSTALL_DIR="/opt/${APP_NAME}"
BIN_DIR="/usr/local/bin"
DESKTOP_DIR="/usr/share/applications"
ICON_DIR="/usr/share/icons/hicolor/256x256/apps"
UDEV_DIR="/etc/udev/rules.d"

REAL_USER="${SUDO_USER:-$USER}"
REAL_HOME=$(getent passwd "$REAL_USER" | cut -d: -f6)
USER_CONFIG_DIR="${REAL_HOME}/.config/opensimwheel"
USER_DATA_DIR="${REAL_HOME}/.local/share/opensimwheel"

if [[ $EUID -ne 0 ]]; then
    echo "Errore: esegui l'installer con sudo (es. sudo ./install.sh)"
    exit 1
fi

echo "==> Installazione di OpenSimWheel HUB 2 in ${INSTALL_DIR}..."

mkdir -p "${INSTALL_DIR}/bin" "${ICON_DIR}"

for exe in opensimwheel_hub osw_wheel_tuner osw_dash_studio osw_overlay_hud osw_udev_manager osw_timing_tower; do
    if [[ -f "./build/${exe}" ]]; then
        cp -v "./build/${exe}" "${INSTALL_DIR}/bin/"
    elif [[ -f "./bin/${exe}" ]]; then
        cp -v "./bin/${exe}" "${INSTALL_DIR}/bin/"
    fi
done

cp -v avvia_*.sh "${INSTALL_DIR}/"
chmod +x "${INSTALL_DIR}"/avvia_*.sh

for dir in dashboards overlays resources web lang arduino scripts; do
    if [[ -d "$dir" ]]; then
        rm -rf "${INSTALL_DIR:?}/${dir}"
        cp -r "$dir" "${INSTALL_DIR}/"
    fi
done

cp -v config.ini osw_bridge.ini "${INSTALL_DIR}/"

cp -v web/icons/opensimwheel_hub_icon.png "${ICON_DIR}/opensimwheel-hub.png"
cp -v web/icons/dash_studio_icon.png "${ICON_DIR}/opensimwheel-dash-studio.png"
cp -v web/icons/opensimwheel_icon.png "${ICON_DIR}/opensimwheel.png"
gtk-update-icon-cache -f -t /usr/share/icons/hicolor 2>/dev/null || true

echo "==> Configurazione directory utente in ${USER_CONFIG_DIR} e ${USER_DATA_DIR}..."
sudo -u "$REAL_USER" mkdir -p "$USER_CONFIG_DIR" "$USER_DATA_DIR/wheel_profiles" "$USER_DATA_DIR/sessions" "$USER_DATA_DIR/logs"

for ini in config.ini osw_bridge.ini; do
    if [[ -f "$ini" && ! -f "${USER_CONFIG_DIR}/${ini}" ]]; then
        sudo -u "$REAL_USER" cp "$ini" "${USER_CONFIG_DIR}/"
    fi
done

if [[ -d "wheel_profiles" ]]; then
    sudo -u "$REAL_USER" cp -rn wheel_profiles/* "${USER_DATA_DIR}/wheel_profiles/" 2>/dev/null || true
fi

APPS=(
    "opensimwheel-hub|osw-hub|avvia_hub.sh|opensimwheel_hub|OpenSimWheel HUB 2|Suite centrale per volanti FFB e telemetria|opensimwheel-hub"
    "opensimwheel-dash-studio|osw-dash-studio|avvia_dash_studio.sh|osw_dash_studio|OpenSimWheel Dash Studio|Editor e visualizzatore dashboard telemetria|opensimwheel-dash-studio"
    "opensimwheel-wheel-tuner|osw-wheel-tuner|avvia_wheel_tuner.sh|osw_wheel_tuner|OpenSimWheel Wheel Tuner|Configurazione Force Feedback e profili volante|opensimwheel"
    "opensimwheel-overlay-hud|osw-overlay-hud|avvia_overlay_hud.sh|osw_overlay_hud|OpenSimWheel Overlay HUD|Overlay telemetria in sovrimpressione|opensimwheel"
    "opensimwheel-timing-tower|osw-timing-tower|avvia_timing_tower.sh|osw_timing_tower|OpenSimWheel Timing Tower|Torre tempi e classifiche live|opensimwheel"
    "opensimwheel-udev-manager|osw-udev-manager|avvia_udev_manager.sh|osw_udev_manager|OpenSimWheel Udev Manager|Gestore permessi USB e periferiche sim-racing|opensimwheel"
)

for entry in "${APPS[@]}"; do
    IFS='|' read -r ID CMD SCRIPT WM_CLASS TITLE COMMENT ICON <<< "$entry"
    ln -sf "${INSTALL_DIR}/${SCRIPT}" "${BIN_DIR}/${CMD}"
    cat > "${DESKTOP_DIR}/${ID}.desktop" <<DESKTOP
[Desktop Entry]
Name=${TITLE}
Comment=${COMMENT}
Exec=${INSTALL_DIR}/${SCRIPT}
Path=${INSTALL_DIR}
Icon=${ICON}
StartupWMClass=${WM_CLASS}
Terminal=false
Type=Application
Categories=Game;Utility;
DESKTOP
done

update-desktop-database "${DESKTOP_DIR}" 2>/dev/null || true

if ls scripts/*.rules 1> /dev/null 2>&1; then
    cp -v scripts/*.rules "${UDEV_DIR}/"
    udevadm control --reload-rules && udevadm trigger
fi

cp -v uninstall.sh "${INSTALL_DIR}/"
chmod +x "${INSTALL_DIR}/uninstall.sh"

echo "==> Installazione completata!"
