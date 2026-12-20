#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APP_NAME="opensimwheel-hub"
INSTALL_DIR="${HOME}/.local/share/${APP_NAME}"
BIN_DIR="${HOME}/.local/bin"
DESKTOP_DIR="${HOME}/.local/share/applications"
ICON_DIR="${HOME}/.local/share/icons/hicolor/256x256/apps"
USER_CONFIG_DIR="${HOME}/.config/opensimwheel"
USER_DATA_DIR="${HOME}/.local/share/opensimwheel"

if [[ $EUID -eq 0 ]]; then
    echo "Errore: non eseguire install.sh con sudo; installa direttamente nella tua home (${INSTALL_DIR})."
    exit 1
fi

echo "==> Installazione di OpenSimWheel HUB 2 in ${INSTALL_DIR}..."

mkdir -p "${INSTALL_DIR}/bin" "${BIN_DIR}" "${DESKTOP_DIR}" "${ICON_DIR}"
mkdir -p "${USER_CONFIG_DIR}" "${USER_DATA_DIR}/wheel_profiles" "${USER_DATA_DIR}/sessions" "${USER_DATA_DIR}/logs"

for exe in opensimwheel_hub osw_wheel_tuner osw_dash_studio osw_overlay_hud osw_udev_manager osw_timing_tower osw_led_studio; do
    if [[ -f "${SCRIPT_DIR}/build/${exe}" ]]; then
        cp -v "${SCRIPT_DIR}/build/${exe}" "${INSTALL_DIR}/bin/"
    elif [[ -f "${SCRIPT_DIR}/bin/${exe}" ]]; then
        cp -v "${SCRIPT_DIR}/bin/${exe}" "${INSTALL_DIR}/bin/"
    else
        echo "Avviso: eseguibile ${exe} non trovato in ./build o ./bin"
    fi
done
chmod +x "${INSTALL_DIR}/bin/"* 2>/dev/null || true

cp -v "${SCRIPT_DIR}"/avvia_*.sh "${INSTALL_DIR}/"
chmod +x "${INSTALL_DIR}"/avvia_*.sh

for dir in dashboards overlays resources web lang arduino scripts wheel_profiles; do
    if [[ -d "${SCRIPT_DIR}/${dir}" ]]; then
        rm -rf "${INSTALL_DIR:?}/${dir}"
        cp -r "${SCRIPT_DIR}/${dir}" "${INSTALL_DIR}/"
    fi
done

if [[ -d "${SCRIPT_DIR}/satellites" ]]; then
    rm -rf "${INSTALL_DIR:?}/satellites"
    cp -r "${SCRIPT_DIR}/satellites" "${INSTALL_DIR}/"
fi

for ini in config.ini osw_bridge.ini; do
    if [[ -f "${SCRIPT_DIR}/${ini}" ]]; then
        if [[ ! -f "${INSTALL_DIR}/${ini}" ]]; then
            cp -v "${SCRIPT_DIR}/${ini}" "${INSTALL_DIR}/"
        fi
        if [[ ! -f "${USER_CONFIG_DIR}/${ini}" ]]; then
            cp -v "${SCRIPT_DIR}/${ini}" "${USER_CONFIG_DIR}/"
        fi
    fi
done

if [[ -d "${SCRIPT_DIR}/wheel_profiles" ]]; then
    cp -rn "${SCRIPT_DIR}/wheel_profiles/"* "${USER_DATA_DIR}/wheel_profiles/" 2>/dev/null || true
fi

for icon_id in opensimwheel-hub opensimwheel-dash-studio opensimwheel-wheel-tuner opensimwheel-overlay-hud opensimwheel-timing-tower opensimwheel-udev-manager opensimwheel-led-studio; do
    if [[ -f "${SCRIPT_DIR}/resources/icons/${icon_id}.png" ]]; then
        cp -v "${SCRIPT_DIR}/resources/icons/${icon_id}.png" "${ICON_DIR}/${icon_id}.png"
    fi
done
gtk-update-icon-cache -f -t "${HOME}/.local/share/icons/hicolor" 2>/dev/null || true

APPS=(
    "opensimwheel-hub|osw-hub|avvia_hub.sh|opensimwheel-hub|OpenSimWheel HUB 2|Suite centrale per volanti FFB e telemetria|opensimwheel-hub"
    "opensimwheel-dash-studio|osw-dash-studio|avvia_dash_studio.sh|opensimwheel-dash-studio|OpenSimWheel Dash Studio|Editor e visualizzatore dashboard telemetria|opensimwheel-dash-studio"
    "opensimwheel-wheel-tuner|osw-wheel-tuner|avvia_wheel_tuner.sh|opensimwheel-wheel-tuner|OpenSimWheel Wheel Tuner|Configurazione Force Feedback e profili volante|opensimwheel-wheel-tuner"
    "opensimwheel-overlay-hud|osw-overlay-hud|avvia_overlay_hud.sh|opensimwheel-overlay-hud|OpenSimWheel Overlay HUD|Overlay telemetria in sovrimpressione|opensimwheel-overlay-hud"
    "opensimwheel-timing-tower|osw-timing-tower|avvia_timing_tower.sh|opensimwheel-timing-tower|OpenSimWheel Timing Tower|Torre tempi e classifiche live|opensimwheel-timing-tower"
    "opensimwheel-udev-manager|osw-udev-manager|avvia_udev_manager.sh|opensimwheel-udev-manager|OpenSimWheel Udev Manager|Gestore permessi USB e periferiche sim-racing|opensimwheel-udev-manager"
    "opensimwheel-led-studio|osw-led-studio|avvia_led_studio.sh|opensimwheel-led-studio|OpenSimWheel LED Studio|Configuratore barra LED RPM e tasti volante|opensimwheel-led-studio"
)

for entry in "${APPS[@]}"; do
    IFS='|' read -r ID CMD SCRIPT WM_CLASS TITLE COMMENT ICON <<< "$entry"
    cat > "${BIN_DIR}/${CMD}" <<WRAPPER
#!/usr/bin/env bash
cd "${INSTALL_DIR}" && exec "${INSTALL_DIR}/${SCRIPT}" "\$@"
WRAPPER
    chmod +x "${BIN_DIR}/${CMD}"

    cat > "${DESKTOP_DIR}/${ID}.desktop" <<DESKTOP
[Desktop Entry]
Name=${TITLE}
Comment=${COMMENT}
Exec=${INSTALL_DIR}/${SCRIPT}
Path=${INSTALL_DIR}
Icon=${ICON_DIR}/${ICON}.png
StartupWMClass=${WM_CLASS}
Terminal=false
Type=Application
Categories=Game;Utility;
DESKTOP
done

for d_dir in "${HOME}/Desktop" "${HOME}/Scrivania"; do
    if [[ -d "${d_dir}" ]]; then
        cp -f "${DESKTOP_DIR}"/opensimwheel-*.desktop "${d_dir}/"
        chmod +x "${d_dir}"/opensimwheel-*.desktop
        for f in "${d_dir}"/opensimwheel-*.desktop; do
            gio set "$f" metadata::trusted true 2>/dev/null || true
        done
    fi
done

update-desktop-database "${DESKTOP_DIR}" 2>/dev/null || true

cp -v "${SCRIPT_DIR}/uninstall.sh" "${INSTALL_DIR}/"
chmod +x "${INSTALL_DIR}/uninstall.sh"

echo ""
echo "==> Installazione utente completata in: ${INSTALL_DIR}"
echo "==> Launcher rapidi creati in: ${BIN_DIR} (es. osw-hub, osw-wheel-tuner)"
echo "==> File .desktop e icone installati in: ${DESKTOP_DIR} e ${ICON_DIR}"
