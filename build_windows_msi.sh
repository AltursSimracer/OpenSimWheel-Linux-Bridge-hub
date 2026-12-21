#!/usr/bin/env bash
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WIN_BUILD="/tmp/osw_win_build"
STAGE_DIR="/tmp/osw_win_stage"
OUT_DIR="${PROJECT_DIR}/release"
VERSION="2.0.1"

mkdir -p "${OUT_DIR}"
rm -rf "${WIN_BUILD}" "${STAGE_DIR}"
mkdir -p "${STAGE_DIR}"

echo "==> 1/4 Cross-compilazione eseguibili Windows x64 (MinGW)..."
cmake -S "${PROJECT_DIR}" -B "${WIN_BUILD}" \
    -DCMAKE_TOOLCHAIN_FILE=/usr/share/mingw/toolchain-mingw64.cmake \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_SKIP_INSTALL_ALL_DEPENDENCY=ON

cmake --build "${WIN_BUILD}" \
    --target opensimwheel_hub osw_wheel_tuner osw_dash_studio osw_overlay_hud osw_udev_manager osw_timing_tower osw_led_studio osw_satellites osw_satellites \
    -j"$(nproc)"

echo "==> 2/4 Raccolta eseguibili, DLL di sistema MinGW e asset..."
for exe in opensimwheel_hub.exe osw_wheel_tuner.exe osw_dash_studio.exe osw_overlay_hud.exe osw_udev_manager.exe osw_timing_tower.exe osw_led_studio.exe; do
    cp -v "${WIN_BUILD}/${exe}" "${STAGE_DIR}/"
done

if [[ -d "${WIN_BUILD}/satellites" ]]; then
    mkdir -p "${STAGE_DIR}/satellites"
    cp -v "${WIN_BUILD}/satellites"/*.exe "${STAGE_DIR}/satellites/" 2>/dev/null || true
fi

MINGW_BIN="/usr/x86_64-w64-mingw32/sys-root/mingw/bin"
for dll in libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll glfw3.dll; do
    if [[ -f "${MINGW_BIN}/${dll}" ]]; then
        cp -v "${MINGW_BIN}/${dll}" "${STAGE_DIR}/"
    fi
done

cp -v "${PROJECT_DIR}/config.ini" "${PROJECT_DIR}/osw_bridge.ini" "${STAGE_DIR}/"
cp -v "${PROJECT_DIR}/resources/win"/*.ico "${STAGE_DIR}/"

for dir in dashboards overlays resources web lang arduino wheel_profiles; do
    if [[ -d "${PROJECT_DIR}/${dir}" ]]; then
        cp -r "${PROJECT_DIR}/${dir}" "${STAGE_DIR}/"
    fi
done

echo "==> 3/4 Generazione manifest WiX e pacchetto installer/uninstaller .MSI..."
WXS_FILE="${WIN_BUILD}/opensimwheel.wxs"
find "${STAGE_DIR}" -mindepth 1 | wixl-heat -p "${STAGE_DIR}/" --component-group OswFiles --var var.SourceDir --directory-ref INSTALLDIR | grep -v "<?ignore" > "${WIN_BUILD}/files.wxs"

cat > "${WXS_FILE}" <<WXS
<?xml version="1.0" encoding="utf-8"?>
<Wix xmlns="http://microsoft.com/wix/2006/wi">
  <Product Id="*"
           Name="OpenSimWheel HUB 2"
           Language="1040"
           Version="${VERSION}.0"
           Manufacturer="OpenSimWheel Project"
           UpgradeCode="8A4F2C1E-9B3D-4E7A-8F12-3C5D6E7F8A9B">
    <Package InstallerVersion="405" Compressed="yes" InstallScope="perMachine" />
    <MajorUpgrade DowngradeErrorMessage="È già installata una versione più recente di OpenSimWheel HUB 2." />
    <MediaTemplate EmbedCab="yes" />

    <Icon Id="HubIcon.exe" SourceFile="\$(var.SourceDir)/hub.ico" />
    <Icon Id="DashIcon.exe" SourceFile="\$(var.SourceDir)/dash_studio.ico" />
    <Icon Id="AppIcon.exe" SourceFile="\$(var.SourceDir)/app.ico" />
    <Property Id="ARPPRODUCTICON" Value="HubIcon.exe" />

    <Directory Id="TARGETDIR" Name="SourceDir">
      <Directory Id="ProgramFiles64Folder">
        <Directory Id="INSTALLDIR" Name="OpenSimWheel HUB 2" />
      </Directory>
      <Directory Id="ProgramMenuFolder">
        <Directory Id="ApplicationProgramsFolder" Name="OpenSimWheel HUB 2" />
      </Directory>
      <Directory Id="DesktopFolder" Name="Desktop" />
    </Directory>

    <DirectoryRef Id="ApplicationProgramsFolder">
      <Component Id="ApplicationShortcuts" Guid="1B2C3D4E-5F6A-7B8C-9D0E-1F2A3B4C5D6E">
        <Shortcut Id="StartMenuHub" Name="OpenSimWheel HUB 2" Description="Centro di controllo OpenSimWheel" Target="[INSTALLDIR]opensimwheel_hub.exe" WorkingDirectory="INSTALLDIR" Icon="HubIcon.exe" />
        <Shortcut Id="StartMenuDash" Name="OpenSimWheel Dash Studio" Description="Editor Dashboard Telemetria" Target="[INSTALLDIR]osw_dash_studio.exe" WorkingDirectory="INSTALLDIR" Icon="DashIcon.exe" />
        <Shortcut Id="StartMenuTuner" Name="OpenSimWheel Wheel Tuner" Description="Calibrazione FFB e Pedali" Target="[INSTALLDIR]osw_wheel_tuner.exe" WorkingDirectory="INSTALLDIR" Icon="AppIcon.exe" />
        <Shortcut Id="StartMenuLedStudio" Name="OpenSimWheel LED Studio" Description="Configuratore LED RPM e Bandiere" Target="[INSTALLDIR]osw_led_studio.exe" WorkingDirectory="INSTALLDIR" Icon="AppIcon.exe" />
        <Shortcut Id="DesktopHub" Directory="DesktopFolder" Name="OpenSimWheel HUB 2" Target="[INSTALLDIR]opensimwheel_hub.exe" WorkingDirectory="INSTALLDIR" Icon="HubIcon.exe" />
        <Shortcut Id="UninstallShortcut" Name="Disinstalla OpenSimWheel HUB 2" Description="Rimuove OpenSimWheel HUB 2" Target="[System64Folder]msiexec.exe" Arguments="/x [ProductCode]" />
        <RemoveFolder Id="CleanUpShortCut" On="uninstall" />
        <RegistryValue Root="HKCU" Key="Software\OpenSimWheel\HUB2" Name="installed" Type="integer" Value="1" KeyPath="yes" />
      </Component>
    </DirectoryRef>

    <Feature Id="ProductFeature" Title="OpenSimWheel HUB 2" Level="1">
      <ComponentGroupRef Id="OswFiles" />
      <ComponentRef Id="ApplicationShortcuts" />
    </Feature>
  </Product>
</Wix>
WXS

wixl -a x64 -D SourceDir="${STAGE_DIR}" \
    "${WXS_FILE}" "${WIN_BUILD}/files.wxs" \
    -o "${OUT_DIR}/OpenSimWheel_HUB_2-v${VERSION}-Windows-x64.msi"

rm -rf "${WIN_BUILD}" "${STAGE_DIR}"

echo ""
echo "==> Installer Windows .MSI generato con successo in:"
ls -lh "${OUT_DIR}/OpenSimWheel_HUB_2-v${VERSION}-Windows-x64.msi"
