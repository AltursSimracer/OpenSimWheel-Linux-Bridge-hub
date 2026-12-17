# OpenSimWheel Linux Bridge Hub — v1.9.0

## Novità principali

### Hardware & Driver Linux (PXN VD10 / GT-ONE + Pedaliera ThrustMaster)
* **Sniffer `udev` non invasivo (`scripts/smart_udev_sniffer.sh`):** applica permessi `uaccess`/`0666` e `ID_INPUT_JOYSTICK=1` preservando i driver FFB nativi del kernel (`hid-universal-pidff`).
* **Avvio immediato in modalità SimHub:** risolto lo sgancio USB della base PXN VD10 all'avvio con 18 pulsanti bianchi fissi e 15 LED subito attivi.
* **Keepalive continuo (1,5s):** mantiene attiva la periferica anche nei menu e in idle evitando il timeout hardware a 45 secondi.

### Automazione Steam / Proton & Sicurezza Kernel
* **Gestione automatica `ptrace_scope`:** imposta `kernel.yama.ptrace_scope=0` all'avvio dell'Hub e lo ripristina a `1` alla chiusura.
* **Watcher multi-simulatore (`scripts/proton_shm_watcher.sh`):** aggancio automatico a **LMU**, **ACC** e **AC EVO** mantenendo l'Hub attivo al cambio o chiusura dei titoli Steam.
* **Flusso UI pulito:** rimossi pulsanti e modali ridondanti; apertura diretta sulla schermata principale e attivazione telemetria al clic su **AVVIA**.

### Telemetria a Zero Latenza (160 Hz)
* **Le Mans Ultimate (LMU):** pulizia automatica di `stop.flag` in `C:\osw_shm`, blocco indice vettura giocatore (`_human_confirmed`) e fix bandiera gialla (`sector_flag == 1`).
* **Assetto Corsa Competizione (ACC):** lettura esatta di `maxRpm` e `maxFuel` da `SPageFileStatic`.
* **Project Motor Racing (PMR):** ricezione multicast UDP su porta `7576` (`224.0.0.150`), decodifica contagiri reale (`n-348`) dal pacchetto `0x02` e filtro `participantId` giocatore (`isPlayer == 1`).
* **Pipeline UDP/HID ottimizzata:** drenaggio coda UDP fino a 1024 pacchetti per ciclo e invio HID a **160 Hz (6 ms)**.

### Dash Studio & Qualità Codice
* **Layout JSON persistente:** salvataggio e caricamento layout tramite `POST/GET /api/studio/layout` e supporto flag `--console`.
* **Suite test verificata:** 100% degli unit test C++ (`ctest`) superati.
