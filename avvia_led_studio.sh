#!/usr/bin/env bash
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "${SCRIPT_DIR}"

if [[ -x "${SCRIPT_DIR}/build/osw_led_studio" ]]; then
    exec "${SCRIPT_DIR}/build/osw_led_studio" "$@"
elif [[ -x "${SCRIPT_DIR}/bin/osw_led_studio" ]]; then
    exec "${SCRIPT_DIR}/bin/osw_led_studio" "$@"
else
    echo "Errore: eseguibile osw_led_studio non trovato. Compila prima con: cmake --build build"
    exit 1
fi
