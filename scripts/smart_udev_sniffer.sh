#!/usr/bin/env bash
set -euo pipefail

RULES_FILE="/etc/udev/rules.d/99-opensimwheel-auto.rules"
NEW_RULES=""

echo "[INFO] Sniffer udev: verifica permessi hidraw per periferiche Sim-Racing..."

while read -r line; do
    vid_pid=$(echo "$line" | awk '{print $6}')
    vid="${vid_pid%%:*}"
    pid="${vid_pid##*:}"
    case "$vid" in
        36e6|044f|046d|0eb7|346e|0483)
            if grep -rq "idVendor.*${vid}.*idProduct.*${pid}" /etc/udev/rules.d/ /usr/lib/udev/rules.d/ 2>/dev/null && \
               grep -rq "hidraw.*${vid}" /etc/udev/rules.d/ /usr/lib/udev/rules.d/ 2>/dev/null; then
                echo "[OK] Regola hidraw gia presente per ${vid}:${pid} -> lascio invariato."
            else
                echo "[+] Aggiungo permesso uaccess hidraw per ${vid}:${pid}"
                NEW_RULES+="SUBSYSTEM==\"hidraw\", ATTRS{idVendor}==\"${vid}\", ATTRS{idProduct}==\"${pid}\", TAG+=\"uaccess\""$'\n'
            fi
            ;;
    esac
done < <(lsusb)

if [ -n "${NEW_RULES}" ]; then
    printf "%s" "${NEW_RULES}" | sudo tee "${RULES_FILE}" >/dev/null
    sudo udevadm control --reload-rules
    sudo udevadm trigger
    echo "[OK] Regole uaccess hidraw aggiornate senza toccare i driver FFB."
else
    echo "[OK] Tutti i dispositivi hanno gia i permessi necessari."
fi
