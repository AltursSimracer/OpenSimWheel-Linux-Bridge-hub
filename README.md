# OpenSimWheel Linux Bridge Hub (C++20)

Router telemetrico multipiattaforma ad alte prestazioni (100Hz core / 40Hz Wi-Fi UDP) scritto in **C++20** con test automatici **GoogleTest**, server web integrato e interfaccia grafica nativa **Dear ImGui**.

## Caratteristiche Principali
- **Supporto Volanti USB HID Nativi (`/dev/hidraw*`):**
  - **PXN VD10 / GT ONE** (`36E6:4003`): attivazione automatica SimHub Mode, barra 15 LED contagiri (**Blu → Rosso → Blu**), flash cambiata e retroilluminazione dinamica 18 pulsanti (bandiere FIA, DRS/ERS, riserva carburante).
  - **Logitech G-Series**, **Fanatec**, **Moza Racing**, **Simagic**: rilevamento automatico via `uevent` e pilotaggio LED.
- **Auto-Sniffer Simulatori (100Hz):**
  - Ascolto simultaneo su porte UDP `9001` (ACC), `9003` (AC), `9005` (LMU/rF2), `9007` (ACE), `9009` (RRRE) e `7576` (PMR).
- **Uscita Rete Wi-Fi & Web Dashboard:**
  - Encoder **F1 2020/2023 UDP** (`porta 20777`) limitato a **40Hz** per evitare *buffer bloat* su reti Wi-Fi.
  - Server HTTP integrato (`porta 8080`) con protezione anti-Path-Traversal per **LiveDash**, **GT3**, **Hybrid**, **Dash Studio**, **Lap Analyzer** e **PitWall Timing**.
- **Interfaccia Grafica Nativa (`osw_hub_gui`):**
  - Finestra Pit-Wall leggera con barra LED live, configurazione `config.ini` e **generatore QR Code nativo in C++20** per collegare istantaneamente smartphone e tablet.

## Installazione Rapida (Linux)
```bash
./install.sh
```

## Compilazione Manuale e Test
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```
