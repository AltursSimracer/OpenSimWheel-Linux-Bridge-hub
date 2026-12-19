#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
APP_DIR="$HOME/.local/share/applications"
ICON_DIR="$HOME/.local/share/icons/hicolor/scalable/apps"

mkdir -p "$APP_DIR" "$ICON_DIR"

# Icona vettoriale SVG racing per tutta la suite
cat << 'EOS' > "$ICON_DIR/opensimwheel.svg"
<svg xmlns="http://w3.org" viewBox="0 0 128 128">
  <rect width="128" height="128" rx="24" fill="#0b111d"/>
  <circle cx="64" cy="64" r="44" fill="none" stroke="#00d2f5" stroke-width="11"/>
  <line x1="64" y1="14" x2="64" y2="28" stroke="#facc15" stroke-width="8" stroke-linecap="round"/>
  <line x1="22" y1="64" x2="106" y2="64" stroke="#334155" stroke-width="9"/>
  <line x1="64" y1="64" x2="64" y2="104" stroke="#334155" stroke-width="9"/>
  <circle cx="64" cy="64" r="16" fill="#0f172a" stroke="#22e15f" stroke-width="4"/>
</svg>
EOS

make_entry() {
    local id="$1"
    local name="$2"
    local comment="$3"
    local exec_script="$4"

    cat << EOS > "$APP_DIR/${id}.desktop"
[Desktop Entry]
Type=Application
Name=$name
Comment=$comment
Exec="$ROOT_DIR/$exec_script"
Path=$ROOT_DIR
Icon=opensimwheel
Terminal=false
Categories=Game;Utility;
EOS
    chmod +x "$APP_DIR/${id}.desktop"
    echo "[OK] Registrato nel menu: $name"
}

make_entry "opensimwheel-hub2"         "OpenSimWheel HUB 2"              "Pit-Wall Telemetry Router & SimHub Bridge"         "avvia_hub.sh"
make_entry "opensimwheel-wheel-tuner"  "OSW Wheel & Pedal Tuner"         "FFB Auto-Center, Soft-Lock & Pedal Curves"         "avvia_wheel_tuner.sh"
make_entry "opensimwheel-dash-studio"  "OSW Dash Studio"                 "Visual Dashboard Generator & Live Player"          "avvia_dash_studio.sh"
make_entry "opensimwheel-overlay-hud"  "OSW Overlay HUD"                 "Transparent In-Game Telemetry Overlay"             "avvia_overlay_hud.sh"
make_entry "opensimwheel-timing-tower"  "OSW Timing Tower make_entry "opensimwheel-udev-manager" Laps"         "Live Timing Tower, Sectors make_entry "opensimwheel-udev-manager" Lap Telemetry"      "avvia_timing_tower.sh"
make_entry "opensimwheel-udev-manager" "OSW udev & hidraw Manager"       "USB Steering Wheel & Pedals Permission Manager"    "avvia_udev_manager.sh"

command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$APP_DIR" || true
echo "[OK] Tutte le 5 applicazioni sono ora disponibili nel menu di sistema!"
