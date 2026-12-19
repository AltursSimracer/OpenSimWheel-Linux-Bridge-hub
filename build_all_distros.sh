#!/usr/bin/env bash
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="/tmp/osw_release_build"
OUT_DIR="${PROJECT_DIR}/release"
VERSION="2.0.0"

echo "==> Pulizia cartelle temporanee..."
rm -rf "${BUILD_DIR}"
mkdir -p "${OUT_DIR}"

echo "==> 1/4 Compilazione binari..."
cmake -S "${PROJECT_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_SKIP_INSTALL_ALL_DEPENDENCY=ON
cmake --build "${BUILD_DIR}" --target opensimwheel_hub osw_wheel_tuner osw_dash_studio osw_overlay_hud osw_udev_manager osw_timing_tower -j"$(nproc)"

echo "==> 2/4 Generazione pacchetto RPM (Fedora / openSUSE / RHEL)..."
cpack --config "${BUILD_DIR}/CPackConfig.cmake" -G RPM -B "${BUILD_DIR}"
mv -v "${BUILD_DIR}"/*.rpm "${OUT_DIR}/"

echo "==> 3/4 Generazione pacchetto DEB (Ubuntu / Debian / Mint)..."
cpack --config "${BUILD_DIR}/CPackConfig.cmake" -G DEB -B "${BUILD_DIR}" || echo "Avviso: generazione DEB saltata (controlla dipendenze shlibdeps)."
mv -v "${BUILD_DIR}"/*.deb "${OUT_DIR}/" 2>/dev/null || true

echo "==> 4/4 Generazione pacchetto portabile TAR.GZ + installer universale (Arch / SteamOS / tutte le distro)..."
STAGE_DIR="${BUILD_DIR}/portable_stage/OpenSimWheel_HUB_2-v${VERSION}"
mkdir -p "${STAGE_DIR}/bin"

for exe in opensimwheel_hub osw_wheel_tuner osw_dash_studio osw_overlay_hud osw_udev_manager osw_timing_tower; do
    cp "${BUILD_DIR}/${exe}" "${STAGE_DIR}/bin/"
done

cp "${PROJECT_DIR}"/avvia_*.sh "${PROJECT_DIR}/install.sh" "${PROJECT_DIR}/uninstall.sh" "${STAGE_DIR}/"
cp "${PROJECT_DIR}/config.ini" "${PROJECT_DIR}/osw_bridge.ini" "${STAGE_DIR}/"
cp "${PROJECT_DIR}/README.md" "${PROJECT_DIR}/RELEASE_NOTES_v2.0.0.md" "${PROJECT_DIR}/LEGGIMI_v2.0.0.txt" "${STAGE_DIR}/"

for dir in dashboards overlays resources web lang arduino scripts wheel_profiles; do
    if [[ -d "${PROJECT_DIR}/${dir}" ]]; then
        cp -r "${PROJECT_DIR}/${dir}" "${STAGE_DIR}/"
    fi
done

tar -czf "${OUT_DIR}/OpenSimWheel_HUB_2-v${VERSION}-Linux-Portable.tar.gz" -C "${BUILD_DIR}/portable_stage" "OpenSimWheel_HUB_2-v${VERSION}"

cp -f "${PROJECT_DIR}/README.md" "${PROJECT_DIR}/RELEASE_NOTES_v2.0.0.md" "${PROJECT_DIR}/LEGGIMI_v2.0.0.txt" "${OUT_DIR}/"
rm -rf "${BUILD_DIR}"

echo ""
echo "==> Build Linux completata! File pronti in: ${OUT_DIR}"
ls -lh "${OUT_DIR}"
