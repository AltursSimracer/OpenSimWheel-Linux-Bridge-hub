#!/usr/bin/env bash
set -euo pipefail

INSTALL_DIR="${HOME}/.local/share/OpenSimWheel"
BIN_DIR="${HOME}/.local/bin"
DESKTOP_DIR="${HOME}/.local/share/applications"

echo "=== Installazione OpenSimWheel Linux Bridge Hub ==="

# 1. Compilazione ottimizzata Release
cmake -B build -DCMAKE_BUILD_TYPE=Release -DENABLE_SANITIZERS=OFF
cmake --build build --parallel

# 2. Copia eseguibili, dashboard web e script Proton
mkdir -p "${INSTALL_DIR}" "${BIN_DIR}" "${DESKTOP_DIR}"
cp -f build/osw_bridge "${INSTALL_DIR}/"
if [ -f build/osw_hub_gui ]; then
    cp -f build/osw_hub_gui "${INSTALL_DIR}/"
fi
rm -rf "${INSTALL_DIR}/web" "${INSTALL_DIR}/scripts"
cp -r web "${INSTALL_DIR}/web"
cp -r scripts "${INSTALL_DIR}/scripts"

if [ ! -f "${INSTALL_DIR}/config.ini" ] && [ -f config.ini ]; then
    cp config.ini "${INSTALL_DIR}/config.ini"
fi

# 3. Collegamenti rapidi nel PATH utente
ln -sf "${INSTALL_DIR}/osw_bridge" "${BIN_DIR}/osw_bridge"
if [ -f "${INSTALL_DIR}/osw_hub_gui" ]; then
    ln -sf "${INSTALL_DIR}/osw_hub_gui" "${BIN_DIR}/osw_hub_gui"
fi

# 4. Icona Applicazioni Desktop
cat << DESKTOP > "${DESKTOP_DIR}/opensimwheel-hub.desktop"
[Desktop Entry]
Type=Application
Name=OpenSimWheel Pit-Wall Hub
Comment=Router telemetrico C++20 per volanti USB HID e Dashboard Web
Exec=sh -c "cd '${INSTALL_DIR}' && ./osw_hub_gui"
Icon=${INSTALL_DIR}/web/opensimwheel_hub_icon.png
Terminal=false
Categories=Game;Utility;
DESKTOP
chmod +x "${DESKTOP_DIR}/opensimwheel-hub.desktop"

# 5. Regole udev per accesso USB HID senza permessi di root
if ls scripts/udev/*.rules >/dev/null 2>&1; then
    echo "[INFO] Installazione regole udev per volanti USB HID (richiede password sudo)..."
    sudo cp -f scripts/udev/*.rules /etc/udev/rules.d/
    sudo udevadm control --reload-rules
    sudo udevadm trigger
fi

echo "=== Installazione completata! ==="
echo "Puoi avviare l'app dal menu Applicazioni ('OpenSimWheel Pit-Wall Hub') oppure da terminale con: osw_hub_gui"
