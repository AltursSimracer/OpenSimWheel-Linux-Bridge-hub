#!/usr/bin/env bash
set -euo pipefail
echo "=== Disinstallazione OpenSimWheel Suite ==="
rm -rf "${HOME}/.local/share/OpenSimWheel"
rm -f "${HOME}/.local/bin/osw_bridge" "${HOME}/.local/bin/osw_hub_gui" "${HOME}/.local/bin/osw_ffb_gui"
rm -f "${HOME}/.local/share/applications/opensimwheel-hub.desktop" \
      "${HOME}/.local/share/applications/opensimwheel-ffb.desktop"
update-desktop-database "${HOME}/.local/share/applications" 2>/dev/null || true
echo "Disinstallazione completata."
