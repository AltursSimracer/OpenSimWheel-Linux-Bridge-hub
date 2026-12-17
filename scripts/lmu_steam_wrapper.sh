#!/usr/bin/env bash
# Copyright (C) 2026 Alex (OpenSimWheel)
# SPDX-License-Identifier: GPL-3.0-or-later

PFX_LMU=""
for cand in \
    "$HOME/.local/share/Steam/steamapps/compatdata/2399420/pfx" \
    "$HOME/.steam/root/steamapps/compatdata/2399420/pfx" \
    "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam/steamapps/compatdata/2399420/pfx" \
    /run/media/*/*/SteamLibrary/steamapps/compatdata/2399420/pfx \
    /run/media/*/*/steamapps/compatdata/2399420/pfx \
    /mnt/*/SteamLibrary/steamapps/compatdata/2399420/pfx \
    /mnt/*/steamapps/compatdata/2399420/pfx; do
    if [ -d "$cand" ]; then
        PFX_LMU="$cand"
        break
    fi
done

if [ -n "$PFX_LMU" ] && [ -x "$PFX_LMU/drive_c/osw_shm/start_lmu_shm.sh" ]; then
    nohup "$PFX_LMU/drive_c/osw_shm/start_lmu_shm.sh" >/tmp/osw_lmu_shm.log 2>&1 &
fi

exec "$@"
