#!/usr/bin/env bash
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="/tmp/osw_release_build"
OUT_DIR="${PROJECT_DIR}/release"
VERSION="2.0.0"

echo "==> Pulizia cartelle temporanee..."
rm -rf "${BUILD_DIR}"
mkdir -p "${OUT_DIR}"
rm -f "${OUT_DIR}"/*.rpm "${OUT_DIR}"/*.deb "${OUT_DIR}"/*.tar.gz "${OUT_DIR}/SHA256SUMS.txt"

echo "==> 1/5 Compilazione binari e suite di test (Release)..."
cmake -S "${PROJECT_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_SKIP_INSTALL_ALL_DEPENDENCY=ON
cmake --build "${BUILD_DIR}" --target opensimwheel_hub osw_wheel_tuner osw_dash_studio osw_overlay_hud osw_udev_manager osw_timing_tower osw_led_studio test_osw -j"$(nproc)"
if cmake --build "${BUILD_DIR}" --target osw_satellites -j"$(nproc)" 2>/dev/null; then
    echo "    Satelliti Proton/Windows compilati."
fi

echo "==> 2/5 Esecuzione unit test automatici..."
ctest --test-dir "${BUILD_DIR}" --output-on-failure

echo "==> 3/5 Generazione pacchetto RPM (Fedora / openSUSE / RHEL)..."
cpack --config "${BUILD_DIR}/CPackConfig.cmake" -G RPM -B "${BUILD_DIR}"
mv -v "${BUILD_DIR}"/*.rpm "${OUT_DIR}/"

echo "==> 4/5 Generazione pacchetto DEB (Ubuntu / Debian / Mint)..."
cpack --config "${BUILD_DIR}/CPackConfig.cmake" -G DEB -B "${BUILD_DIR}" || echo "Avviso: generazione DEB saltata (controlla dipendenze shlibdeps)."
mv -v "${BUILD_DIR}"/*.deb "${OUT_DIR}/" 2>/dev/null || true

echo "==> 5/5 Generazione pacchetto portabile TAR.GZ + SHA256SUMS..."
STAGE_DIR="${BUILD_DIR}/portable_stage/OpenSimWheel_HUB_2-v${VERSION}"
mkdir -p "${STAGE_DIR}/bin"

for exe in opensimwheel_hub osw_wheel_tuner osw_dash_studio osw_overlay_hud osw_udev_manager osw_timing_tower osw_led_studio; do
    cp "${BUILD_DIR}/${exe}" "${STAGE_DIR}/bin/"
done

if [[ -d "${BUILD_DIR}/satellites" ]]; then
    mkdir -p "${STAGE_DIR}/satellites"
    cp "${BUILD_DIR}/satellites/"*.exe "${STAGE_DIR}/satellites/" 2>/dev/null || true
fi

cp "${PROJECT_DIR}"/avvia_*.sh "${PROJECT_DIR}/install.sh" "${PROJECT_DIR}/uninstall.sh" "${STAGE_DIR}/"
cp "${PROJECT_DIR}/config.ini" "${PROJECT_DIR}/osw_bridge.ini" "${STAGE_DIR}/"
cp "${PROJECT_DIR}/README.md" "${PROJECT_DIR}/RELEASE_NOTES_v2.0.0.md" "${PROJECT_DIR}/LEGGIMI_v2.0.0.txt" "${PROJECT_DIR}/LICENSE" "${STAGE_DIR}/"

for dir in dashboards overlays resources web lang arduino scripts wheel_profiles; do
    if [[ -d "${PROJECT_DIR}/${dir}" ]]; then
        cp -r "${PROJECT_DIR}/${dir}" "${STAGE_DIR}/"
    fi
done

tar -czf "${OUT_DIR}/OpenSimWheel_HUB_2-v${VERSION}-Linux-Portable.tar.gz" -C "${BUILD_DIR}/portable_stage" "OpenSimWheel_HUB_2-v${VERSION}"

cp -f "${PROJECT_DIR}/README.md" "${PROJECT_DIR}/RELEASE_NOTES_v2.0.0.md" "${PROJECT_DIR}/LEGGIMI_v2.0.0.txt" "${OUT_DIR}/"

(
    cd "${OUT_DIR}"
    sha256sum *.rpm *.deb *.tar.gz *.msi 2>/dev/null > SHA256SUMS.txt || sha256sum *.rpm *.tar.gz > SHA256SUMS.txt
)
cp -f "${OUT_DIR}/SHA256SUMS.txt" "${PROJECT_DIR}/SHA256SUMS.txt"

rm -rf "${BUILD_DIR}"

echo ""
echo "==> Build Linux v${VERSION} completata! File pronti in: ${OUT_DIR}"
ls -lh "${OUT_DIR}"
