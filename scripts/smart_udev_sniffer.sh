#!/usr/bin/env bash
set -euo pipefail

RULES_FILE="/etc/udev/rules.d/99-opensimwheel-auto.rules"
KNOWN_VIDS=("36e6" "044f" "046d" "0eb7" "346e" "0483" "16d0")
NEW_RULES=""

echo "[INFO] Sniffer udev: controllo periferiche Sim-Racing collegate..."

for vid in "${KNOWN_VIDS[@]}"; do
    # Verifica se almeno una periferica con questo VID e collegata
    if lsusb -d "${vid}:" >/dev/null 2>&1; then
        # Controlla se esiste gia una regola udev di sistema o utente per questo VID
        if grep -rqi "${vid}" /etc/udev/rules.d/ /usr/lib/udev/rules.d/ 2>/dev/null; then
            echo "[OK] Regole udev gia presenti per VID ${vid} -> lascio invariato."
        else
            echo "[+] Nessuna regola trovata per VID ${vid} -> preparo regola uaccess non invasiva."
            NEW_RULES+="# Auto-rilevato da OpenSimWheel Sniffer (VID ${vid})"$'\n'
            NEW_RULES+="SUBSYSTEM==\"hidraw\", ATTRS{idVendor}==\"${vid}\", TAG+=\"uaccess\""$'\n'
            NEW_RULES+="SUBSYSTEM==\"input\", ATTRS{idVendor}==\"${vid}\", TAG+=\"uaccess\""$'\n'
        fi
    fi
done

if [ -n "${NEW_RULES}" ]; then
    echo "[INFO] Installazione regole udev solo per periferiche scoperte (richiede sudo)..."
    printf "%s" "${NEW_RULES}" | sudo tee "${RULES_FILE}" >/dev/null
    sudo udevadm control --reload-rules
    sudo udevadm trigger
    echo "[OK] Nuove regole udev applicate."
else
    echo "[OK] Tutte le periferiche collegate hanno gia regole valide: nessuna modifica necessaria."
fi
