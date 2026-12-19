#!/usr/bin/env bash
set -euo pipefail
echo "=== Disinstallazione OpenSimWheel Suite ==="
rm -rf "${HOME}/.local/share/OpenSimWheel"
rm -f "${HOME}/.local/bin/osw_bridge" "${HOME}/.local/bin/osw_hub_gui" "${HOME}/.local/bin/osw_ffb_gui"
rm -f "${HOME}/.local/share/applications/opensimwheel-hub.desktop" \
      "${HOME}/.local/share/applications/opensimwheel-ffb.desktop" \
      "${HOME}/.local/share/applications/opensimwheel-console.desktop" \
      "${HOME}/.local/share/applications/opensimwheel-dash-studio.desktop" \
      "${HOME}/.local/share/icons/hicolor/256x256/apps/opensimwheel-hub.png" \
      "${HOME}/.local/share/icons/hicolor/256x256/apps/opensimwheel-ffb.png" \
      "${HOME}/.local/share/icons/hicolor/256x256/apps/opensimwheel-console.png" \
      "${HOME}/.local/share/icons/hicolor/256x256/apps/opensimwheel-dash-studio.png" \
      "${HOME}/.local/share/icons/hicolor/scalable/apps/opensimwheel-ffb.svg" \
      "${HOME}/Desktop/opensimwheel-hub.desktop" \
      "${HOME}/Desktop/opensimwheel-ffb.desktop" \
      "${HOME}/Desktop/opensimwheel-console.desktop" \
      "${HOME}/Desktop/opensimwheel-dash-studio.desktop" \
      "${HOME}/Scrivania/opensimwheel-hub.desktop" \
      "${HOME}/Scrivania/opensimwheel-ffb.desktop" \
      "${HOME}/Scrivania/opensimwheel-console.desktop" \
      "${HOME}/Scrivania/opensimwheel-dash-studio.desktop"
update-desktop-database "${HOME}/.local/share/applications" 2>/dev/null || true
gtk-update-icon-cache -f -t "${HOME}/.local/share/icons/hicolor" 2>/dev/null || true
echo "Disinstallazione completata."
