#!/usr/bin/env bash
set -euo pipefail
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# Modalità sviluppo locale (cartella build/)
if [[ -x "$DIR/build/osw_timing_tower" ]]; then
    exec "$DIR/build/osw_timing_tower" "$@"
fi

# Modalità installata (/opt/opensimwheel-hub/bin/)
USER_CONFIG_DIR="${HOME}/.config/opensimwheel"
USER_DATA_DIR="${HOME}/.local/share/opensimwheel"
mkdir -p "$USER_CONFIG_DIR" "$USER_DATA_DIR/wheel_profiles" "$USER_DATA_DIR/sessions" "$USER_DATA_DIR/logs"

for ini in config.ini osw_bridge.ini; do
    if [[ -f "$DIR/$ini" && ! -f "$USER_CONFIG_DIR/$ini" ]]; then
        cp "$DIR/$ini" "$USER_CONFIG_DIR/"
    fi
done

if [[ -d "$DIR/wheel_profiles" ]]; then
    cp -rn "$DIR/wheel_profiles/"* "$USER_DATA_DIR/wheel_profiles/" 2>/dev/null || true
fi

exec "$DIR/bin/osw_timing_tower" "$@"
