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
    echo "Errore: esegui l'uninstaller con sudo (es. sudo ./uninstall.sh)"
    exit 1
fi

echo "==> Rimozione file di sistema di OpenSimWheel HUB 2..."

rm -rf "${INSTALL_DIR}"
rm -f "${BIN_DIR}"/osw-{hub,dash-studio,overlay-hud,timing-tower,udev-manager,wheel-tuner}
rm -f "${DESKTOP_DIR}"/opensimwheel-{hub,dash-studio,wheel-tuner,overlay-hud,timing-tower,udev-manager}.desktop
rm -f "${ICON_DIR}"/{opensimwheel-hub,opensimwheel-dash-studio,opensimwheel}.png

gtk-update-icon-cache -f -t /usr/share/icons/hicolor 2>/dev/null || true
update-desktop-database "${DESKTOP_DIR}" 2>/dev/null || true

if ls "${UDEV_DIR}"/*opensimwheel*.rules 1> /dev/null 2>&1; then
    rm -f "${UDEV_DIR}"/*opensimwheel*.rules
    udevadm control --reload-rules && udevadm trigger
fi

read -r -p "Vuoi eliminare anche configurazioni, profili volante e sessioni in ${REAL_HOME}? [s/N] " risp
if [[ "$risp" =~ ^[sS]$ ]]; then
    rm -rf "${USER_CONFIG_DIR}" "${USER_DATA_DIR}"
    echo "==> Dati utente rimossi."
else
    echo "==> Configurazioni e profili utente mantenuti in ${USER_CONFIG_DIR} e ${USER_DATA_DIR}."
fi

echo "==> Disinstallazione completata."
