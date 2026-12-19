#!/usr/bin/env bash
set -euo pipefail

RULES_FILE="/etc/udev/rules.d/99-opensimwheel-auto.rules"
NEW_RULES=""

echo "[INFO] Sniffer udev: verifica permessi e classificazione joystick per periferiche Sim-Racing..."

while read -r line; do
    vid_pid=$(echo "$line" | awk '{print $6}')
    vid="${vid_pid%%:*}"
    pid="${vid_pid##*:}"
    case "$vid" in
        36e6|044f|046d|0eb7|346e|0483)
            if ! grep -rq "hidraw.*${vid}" /etc/udev/rules.d/ /usr/lib/udev/rules.d/ 2>/dev/null; then
                NEW_RULES+="SUBSYSTEM==\"hidraw\", ATTRS{idVendor}==\"${vid}\", ATTRS{idProduct}==\"${pid}\", MODE=\"0666\", TAG+=\"uaccess\""$'\n'
            fi
            # Pedaliere e periferiche senza pulsanti (es. Thrustmaster 044f:b371) richiedono ID_INPUT_JOYSTICK=1 per Proton/SDL2
            if [ "${vid}:${pid}" = "044f:b371" ]; then
                NEW_RULES+="SUBSYSTEM==\"input\", ATTRS{idVendor}==\"${vid}\", ATTRS{idProduct}==\"${pid}\", ENV{ID_INPUT_JOYSTICK}=\"1\", TAG+=\"uaccess\""$'\n'
            fi
            ;;
    esac
done < <(lsusb)

if [ -n "${NEW_RULES}" ]; then
    printf "%s" "${NEW_RULES}" | sudo tee "${RULES_FILE}" >/dev/null
    sudo udevadm control --reload-rules
    sudo udevadm trigger --subsystem-match=input --subsystem-match=hidraw
    echo "[OK] Regole uaccess e joystick applicate senza toccare i driver FFB."
else
    echo "[OK] Tutte le periferiche hanno gia i permessi necessari."
fi
