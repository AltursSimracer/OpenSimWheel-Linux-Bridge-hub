# OpenSimWheel Linux Bridge Hub v1.9.0 (C++20)

Router telemetrico multipiattaforma ad alte prestazioni (**100Hz core / 40Hz Wi-Fi UDP**) scritto in **C++20** con **25 unit test automatici**, server web integrato e interfaccia grafica nativa **Dear ImGui** in **5 lingue (`IT / EN / DE / FR / ES`)**.

## Installazione Rapida su Qualsiasi Linux
Compatibile con **Fedora, Nobara, Ubuntu, Debian, Linux Mint, Arch, Manjaro, EndeavourOS, SteamOS, Bazzite e openSUSE**:

### Metodo 1: Pacchetto Precompilato (Consigliato anche per SteamOS / Steam Deck)
1. Scarica `OpenSimWheel-Hub-v1.9.0-Linux-x86_64.tar.gz` dalla sezione [Releases](https://github.com).
2. Estrai l'archivio ed esegui:
```bash
cd OpenSimWheel-Hub-Linux
./install.sh
```

### Metodo 2: Da Sorgente (Auto-installa le dipendenze su Fedora, Ubuntu, Debian, Arch, openSUSE)
```bash
git clone https://github.com
cd OpenSimWheel-Linux-Bridge-hub
./install.sh
```

Dopo l'installazione avvia **OpenSimWheel Pit-Wall Hub** dal menu Applicazioni oppure da terminale:
```bash
osw_hub_gui
```

## Caratteristiche Principali
- **Volanti USB HID Nativi (`/dev/hidraw*`):** PXN VD10 / GT ONE (`36E6:4003` con SimHub Mode e LED Blu-Rosso-Blu), Logitech, Fanatec, Moza Racing, Simagic.
- **Auto-Sniffer Simulatori (100Hz):** ACC (`9001`), AC (`9003`), LMU/rF2 (`9005`), ACE (`9007`), RRRE (`9009`), PMR (`7576`) + ponte `/dev/shm` per Steam Proton.
- **Sicurezza Kernel Temporanea (`ptrace_scope`):** sblocco in RAM solo mentre l'Hub è attivo e ripristino automatico alla chiusura.
- **Web Dashboard & QR Code Nativo (`porta 8080`):** LiveDash, GT3, Hybrid, Dash Studio (42 widget), Lap Analyzer e PitWall Timing.
