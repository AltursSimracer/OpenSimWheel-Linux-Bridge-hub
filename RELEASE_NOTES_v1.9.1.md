# OpenSimWheel Suite v1.9.1 — Release Notes

## Novità e Miglioramenti Principali
- **Interfaccia Grafica Dear ImGui Pulita e Uniforme:** Rimossi i contenitori interni ridondanti e lo scroll da tutte le maschere di *Pit-Wall Hub* e *Console Hub*, uniformando lo stile visivo con *FFB Control Hub*.
- **OpenSimWheel Console Hub Dedicato (`osw_console_gui`):** Maschera dedicata per **PS4/PS5 (Gran Turismo 7 UDP 33739)**, **Xbox (Forza UDP 5300)** e **F1 Console (UDP 20778)** con selettore rapido piattaforma, launcher separato e AppImage dedicata (`OpenSimWheel-Console-Hub-v1.9.1-Linux-x86_64.AppImage`).
- **Percorsi Icone e Risorse `assets/` Standardizzati:** Allineati tutti i percorsi di installazione XDG Hicolor (`opensimwheel-hub`, `opensimwheel-console`, `opensimwheel-ffb`, `opensimwheel-dash-studio`) alla directory `assets/` e separate le classi finestra (`StartupWMClass`).
- **Stabilità USB HID PXN (VD10 / GT ONE):** Keep-alive ridotto a `1000 ms` con rinnovo continuo di `simhub_mode` per prevenire autosuspend/timeout hardware.
- **Documentazione Aggiornata:** Corretti i link ai badge, aggiornate le guide multilingua (`IT / EN / DE / FR / ES`) e il workflow CI/CD GitHub Actions per generare automaticamente entrambi i pacchetti AppImage e l'installer `.run`.
