# OpenSimWheel HUB 2 (v2.0.0)

<p align="center">
  <a href="https://github.com"><img src="https://shields.io" alt="Release" /></a>
  <a href="https://github.com"><img src="https://shields.io" alt="Downloads" /></a>
  <img src="https://shields.io" alt="C++20" />
  <img src="https://shields.io" alt="Linux / SteamOS / Windows" />
  <img src="https://shields.io" alt="License: GPL-3.0" />
  <a href="https://ko-fi.com"><img src="https://shields.io" alt="Ko-fi" /></a>
  <a href="https://paypal.me"><img src="https://shields.io" alt="PayPal" /></a>
</p>


<p align="center">
  <img src="web/icons/opensimwheel_hub_banner.png" alt="OpenSimWheel HUB 2 Banner" width="760" />
</p>

## Interfaccia Multilingua / Multilanguage UI (5 Lingue)
Tradotto interamente in **5 lingue** (`lang/*.ini`) selezionabili dalla barra superiore con salvataggio automatico:
* Italiano (`it`)
* English (`en`)
* Deutsch (`de`)
* Español (`es`)
* Français (`fr`)

## Introduzione alla v2.0.0
**OpenSimWheel HUB 2** porta telemetria universale e controllo hardware Direct Drive su **Linux, SteamOS e Windows** in **C++20 nativo** con interfaccia accelerata **Dear ImGui + OpenGL** e server WebSocket integrato.

## I 6 Tools della Suite
1. **OpenSimWheel HUB 2 (`osw-hub`):** hub centrale con auto-sniffer 100Hz (PC e Console UDP), satelliti Proton/Windows, router LED/display USB HID, Web Live Dash (porta `8080`) e avviso aggiornamenti GitHub.
2. **Dash Studio (`osw-dash-studio`):** editor e visualizzatore di dashboard telemetriche per monitor e tablet.
3. **Wheel & Pedal Tuner (`osw-wheel-tuner`):** calibrazione Force Feedback Direct Drive, auto-centratura, soft-lock e curve pedali.
4. **Overlay HUD (`osw-overlay-hud`):** telemetria in sovrimpressione a bassa latenza in pista.
5. **Timing Tower (`osw-timing-tower`):** torre tempi, settori e classifiche live.
6. **Udev Manager (`osw-udev-manager`):** configurazione permessi USB/HID (`/dev/hidraw*`) su Linux.

## Installazione Rapida
* **Fedora / Nobara / openSUSE (`.rpm`):** `sudo dnf install ./opensimwheel-hub-2.0.0-Linux.rpm` (rimozione: `sudo dnf remove opensimwheel-hub`)
* **Ubuntu / Debian / Mint (`.deb`):** `sudo apt install ./opensimwheel-hub-2.0.0-Linux.deb` (rimozione: `sudo apt remove opensimwheel-hub`)
* **Arch / SteamOS / Tutte le distro (`.tar.gz`):** estrai e lancia `./install.sh` (rimozione: `./uninstall.sh`)
* **Windows 10/11 64-bit (`.msi`):** avvia `OpenSimWheel_HUB_2-v2.0.0-Windows-x64.msi`

## Supporta il Progetto
* **Ko-fi:** https://ko-fi.com/alturs

* **PayPal:** https://paypal.me/Alturs329

* **GitHub:** https://github.com/AltursSimracer/OpenSimWheel-Linux-Bridge-hub

