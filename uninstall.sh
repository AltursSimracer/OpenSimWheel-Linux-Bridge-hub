#!/usr/bin/env bash
set -euo pipefail

APP_NAME="opensimwheel-hub"
INSTALL_DIR="${HOME}/.local/share/${APP_NAME}"
BIN_DIR="${HOME}/.local/bin"
DESKTOP_DIR="${HOME}/.local/share/applications"
ICON_DIR="${HOME}/.local/share/icons/hicolor/256x256/apps"
USER_CONFIG_DIR="${HOME}/.config/opensimwheel"
USER_DATA_DIR="${HOME}/.local/share/opensimwheel"

echo "==> Rimozione file utente di OpenSimWheel HUB 2 da ${INSTALL_DIR}..."

rm -rf "${INSTALL_DIR}"
rm -f "${BIN_DIR}"/osw-{hub,dash-studio,overlay-hud,timing-tower,udev-manager,wheel-tuner,led-studio}
rm -f "${DESKTOP_DIR}"/opensimwheel-{hub,dash-studio,wheel-tuner,overlay-hud,timing-tower,udev-manager,led-studio}.desktop
rm -f "${ICON_DIR}"/opensimwheel-{hub,dash-studio,wheel-tuner,overlay-hud,timing-tower,udev-manager,led-studio}.png
rm -f "${HOME}/Desktop"/opensimwheel-{hub,dash-studio,wheel-tuner,overlay-hud,timing-tower,udev-manager,led-studio}.desktop
rm -f "${HOME}/Scrivania"/opensimwheel-{hub,dash-studio,wheel-tuner,overlay-hud,timing-tower,udev-manager,led-studio}.desktop

gtk-update-icon-cache -f -t "${HOME}/.local/share/icons/hicolor" 2>/dev/null || true
update-desktop-database "${DESKTOP_DIR}" 2>/dev/null || true

read -r -p "Vuoi eliminare anche configurazioni, profili volante e sessioni in ${HOME}? [s/N] " risp
if [[ "$risp" =~ ^[sS]$ ]]; then
    rm -rf "${USER_CONFIG_DIR}" "${USER_DATA_DIR}"
    echo "==> Dati utente rimossi."
else
    echo "==> Configurazioni e profili utente mantenuti in ${USER_CONFIG_DIR} e ${USER_DATA_DIR}."
fi

echo "==> Disinstallazione completata."
