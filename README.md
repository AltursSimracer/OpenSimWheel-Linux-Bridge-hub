
# OpenSimWheel HUB 2 (v2.0.0)

[![Release](https://img.shields.io/github/v/release/AltursSimracer/OpenSimWheel-Linux-Bridge-hub?style=for-the-badge&color=2ea44f)](https://github.com/AltursSimracer/OpenSimWheel-Linux-Bridge-hub/releases) [![Downloads](https://img.shields.io/github/downloads/AltursSimracer/OpenSimWheel-Linux-Bridge-hub/total?style=for-the-badge&color=orange)](https://github.com/AltursSimracer/OpenSimWheel-Linux-Bridge-hub/releases) ![C++20](https://img.shields.io/badge/C%2B%2B20-00599C?style=for-the-badge&logo=cplusplus&logoColor=white) ![Linux / SteamOS](https://img.shields.io/badge/Linux%20%7C%20SteamOS-FCC624?style=for-the-badge&logo=linux&logoColor=black) [![License: GPL-3.0](https://img.shields.io/badge/License-GPLv3-blue?style=for-the-badge)](LICENSE.txt) [![Ko-fi](https://img.shields.io/badge/Ko--fi-Support%20me-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://ko-fi.com) [![PayPal](https://img.shields.io/badge/PayPal-Donate-00457C?style=for-the-badge&logo=paypal&logoColor=white)](https://paypal.me/Alturs329)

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

  <img width="1361" height="854" alt="Schermata_20261219_213306" src="https://github.com/user-attachments/assets/c7f64fbc-d234-455f-a603-3839347dd94a" />
<img width="1543" height="950" alt="Schermata_20261219_212713" src="https://github.com/user-attachments/assets/6e9679bb-fa8c-4d12-9240-c35736475e5e" />
<img width="1229" height="559" alt="Schermata_20261219_212545" src="https://github.com/user-attachments/assets/fcf9dac5-1222-4b1c-b2a6-862004ec31f5" />
<img width="1287" height="752" alt="Schermata_20261219_211409" src="https://github.com/user-attachments/assets/9ee006f5-a091-400d-a073-7453839675a5" />
<img width="1145" height="826" alt="Schermata_20261219_210252" src="https://github.com/user-attachments/assets/757315aa-89b2-45ac-b4e7-eb827a7ab128" />
<img width="1262" height="856" alt="Schermata_20261219_210232" src="https://github.com/user-attachments/assets/e9cb78ed-d66d-4336-9d58-08095ed36b62" />
<img width="1146" height="1034" alt="Schermata_20261219_210209" src="https://github.com/user-attachments/assets/1966aa4e-c5ac-447e-a103-eded28859320" />
<img width="1259" height="792" alt="Schermata_20261219_210149" src="https://github.com/user-attachments/assets/fe77d939-a413-48f0-b60d-439a42faab71" />
<img width="1219" height="951" alt="Schermata_20261219_210123" src="https://github.com/user-attachments/assets/29e1e7e1-3b47-4d41-bb14-c4c83ea03d0d" />

## Multilingual UI (5 Languages)
Fully translated into **5 languages** (`lang/*.ini`), selectable via the top bar with automatic saving:

* Italiano (`it`)
* English (`en`)
* Deutsch (`de`)
* Español (`es`)
* Français (`fr`)

## Introduction to v2.0.0
**OpenSimWheel HUB 2** brings universal telemetry and Direct Drive hardware control to **Linux, SteamOS, and Windows**. Built in **native C++20**, it features a high-performance interface powered by **Dear ImGui + OpenGL** and includes an integrated WebSocket server.

## The 6 Tools in the Suite
1. **OpenSimWheel HUB 2 (`osw-hub`):** A central hub featuring a 100Hz auto-sniffer (for PC and console UDP), support for Proton/Windows satellites, a router for USB HID LEDs/displays, a Web Live Dash (accessible via port `8080`), and GitHub update notifications.
2. **Dash Studio (`osw-dash-studio`):** An editor and viewer for telemetry dashboards, designed for use on monitors and tablets.
3. **Wheel & Pedal Tuner (`osw-wheel-tuner`):** Tools for Direct Drive Force Feedback calibration, auto-centering, soft-lock configuration, and pedal response curves.
4. **Overlay HUD (`osw-overlay-hud`):** Low-latency, on-track telemetry overlays.
5. **Timing Tower (`osw-timing-tower`):** A live timing tower displaying sector times and race standings.
6. **Udev Manager (`osw-udev-manager`):** A utility for managing USB/HID permissions (`/dev/hidraw*`) on Linux systems. ## Quick Installation
* **Fedora / Nobara / openSUSE (`.rpm`):** `sudo dnf install ./opensimwheel-hub-2.0.0-Linux.rpm` (to remove: `sudo dnf remove opensimwheel-hub`)
* **Ubuntu / Debian / Mint (`.deb`):** `sudo apt install ./opensimwheel-hub-2.0.0-Linux.deb` (to remove: `sudo apt remove opensimwheel-hub`)
* **Arch / SteamOS / All other distros (`.tar.gz`):** extract and run `./install.sh` (to remove: `./uninstall.sh`)
* **Windows 10/11 64-bit (`.msi`):** launch `OpenSimWheel_HUB_2-v2.0.0-Windows-x64.msi`

## Support the Project
* **Ko-fi:** https://ko-fi.com/alturs

* **PayPal:** https://paypal.me/Alturs329

* **GitHub:** https://github.com/AltursSimracer/OpenSimWheel-Linux-Bridge-hub




