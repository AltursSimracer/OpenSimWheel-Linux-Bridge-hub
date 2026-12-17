# OpenSimWheel Dash Studio — Guida Completa (v1.8.1)

**OpenSimWheel Dash Studio** è l'editor visuale drag-and-drop integrato in **OpenSimWheel Linux Bridge** che permette di progettare, personalizzare, testare ed esportare dashboard telemetriche reali per 2° monitor, tablet (iPad / Android) e smartphone senza scrivere codice.

---

## 1. Avvio Rapido
* **Dal Desktop / Menu Applicazioni:** clicca sull'icona **OpenSimWheel Dash Studio** (oppure esegui `./avvia_dash_studio.sh`).
* **Dall'Hub C++ (ImGui):** avvia **OpenSimWheel Hub** (`./avvia_cpp.sh`), seleziona una dashboard dalla riga **`STUDIO:`** e clicca su **`APRI SU MONITOR / BROWSER`** oppure **`COPIA URL (iPad / Telefono)`**.

---

## 2. Barra Strumenti Superiore
* **Template 1-Clic...:** carica immediatamente un layout preconfigurato:
  * **GT3 Pro (3 Colonne):** layout gara endurance con spie allarme, gomme IMO/PSI, elettronica TC/ABS, delta, marcia, giri, tempi e carburante.
  * **Storiche 60 / 70 (Lancette + Gemme):** strumenti circolari analogici (RPM, Tachimetro, Olio BAR, Acqua °C, Voltmetro 12V, Benzina) e spie a gemma su sfondo pelle/radica.
  * **Youngtimer 80 / 90 (Barre LED + Turbo):** contagiri digitale verde/giallo/rosso, barra Turbo Boost a segmenti, computer di bordo e spie classiche.
  * **Moderne OLED & Supercar:** cluster ad arco centrale OLED, TPMS gomme, Trip Info, G-Force e Banner Bandiere FIA.
* **Risoluzione Schermo:** adatta il piano di lavoro a tablet 7", 10", iPad, 1280x720 o Full HD 1920x1080.
* **Sfondo / Texture:** Carbonio 3D, Vetro OLED Scuro, Metallo Spazzolato, Pelle Classica o Grigio Antracite.
* **Simulazione: OFF / ON:**
  * Con **OFF**, legge la telemetria live dall'Hub C++ (o dallo script di test `scripts/test_race_sim.py` sulla porta `8080`).
  * Con **ON**, anima tutti gli strumenti direttamente nell'editor anche senza simulatore avviato.
* **P1 / P2 / P3 (Sistema Multi-Pagina):** consente di creare fino a 3 schermate distinte nella stessa dashboard (es. `P1` Gara, `P2` Qualifica, `P3` Pit & Gomme). Nelle dashboard esportate si cambia pagina toccando l'indicatore in basso, facendo doppio tap sullo schermo oppure con i tasti `1`, `2`, `3` e `Freccia Destra / Sinistra`.
* **Pop-up Avvisi:** mostra per 2 secondi un riquadro ad alto contrasto al centro dello schermo quando cambiano i parametri di guida:
  * Sulle dashboard **GT3 / Moderne**: avvisa su cambi di **TC**, **ABS**, **Brake Bias**, **Engine Map**, **Bandiere FIA** e **Riserva Carburante**.
  * Sulle dashboard **Storiche 60/70 & Youngtimer 80/90**: disattiva automaticamente i pop-up elettronici anacronistici (TC/ABS/MAP/BB) mantenendo attive **Bandiere FIA** e **Riserva Carburante**.
* **Nome file + Esporta Dash (.html):** salva direttamente la dashboard pronta all'uso nella cartella dell'installazione (`~/.local/share/OpenSimWheel/web/<nome>.html`), rendendola subito visibile nella finestra ImGui dell'Hub.
* **Dash Salvate... (`Apri` / `Elimina`):** elenca le dashboard custom salvate in `web/` permettendo di aprirle in una nuova finestra o eliminarle con un clic.
* **Salva JSON / Carica JSON:** salva o ricarica il progetto modificabile in formato `.json`.

---

## 3. Catalogo Completo dei 42 Widget Disponibili

### Moduli GT3 Pro (a Pezzi)
* **Blocco Gomme & Freni GT3 (`tires_gt3`):** 4 gomme con temperature **IMO** (Interno / Centro / Esterno) colorate dinamicamente, pressione **PSI** e temperatura dischi freno.
* **Blocco Tempi GT3 (`laptimes_gt3`):** giro attuale/predittivo, ultimo giro (`LAST`) e miglior giro (`BEST`).
* **Blocco Fuel GT3 (`fuel_gt3`):** litri residui, consumo medio (`L/LAP`) e giri stimati rimanenti.
* **Pillola Delta Piena (`delta_pill`):** riquadro a pieno colore verde (in vantaggio) o rosso (in ritardo) con distacco in millesimi.
* **Barra Gas/Freno Orizzontale (`pedals_h`):** barre contrapposte ad alta reattività per acceleratore e freno.
* **Elettronica GT3 (`gt3_electronics`):** quadro compatto con `TC`, `ABS`, `MAP` e `Brake Bias %`.
* **Distacchi GT3 (`gt3_gap`):** posizione in gara e distacchi in tempo reale dal pilota davanti (`AHEAD`) e dietro (`BEHIND`).
* **Mappatura Motore Pro (`engine_map_pro`):** numero mappatura (1–8), barra a tacche e profilo attivo (`QUALY`, `RACE`, `ENDUR`, `ECO`, `WET`).
* **Spie Allarme (`warning_lights`):** 3 spie meccaniche (`FUEL`, `TEMP`, `BRK`).
* **Icone Auto (`car_icons`):** stato `LIGHTS`, `WIPER`, `PIT`, `BATT`.
* **Cerchio G-Force Live (`gforce`):** accelerometro longitudinale e laterale.
* **Barra Carburante Grafica (`fuel_bar`):** barra livello carburante con autonomia in giri.

### Storiche 60 / 70
* **Manometro Olio BAR (`dial_oil_press`):** strumento circolare a lancetta 0–8 BAR.
* **Voltmetro Classico 12V (`dial_amp`):** strumento circolare a lancetta 8–16V.
* **Spie a Gemma Anni 60/70 (`vintage_lamps`):** 4 gemme luminose classiche (`OIL`, `GEN`, `RES`, `HIGH`).
* **Manometro Acqua/Olio (`dial_temp`):** termometro circolare a lancetta 50–130°C.

### Youngtimer 80 / 90
* **Contagiri Digitale a Barre 80s (`retro80_rpm_bar`):** scala a 20 segmenti verde/giallo/rosso con lettura digitale RPM.
* **Turbo Boost a Segmenti (`retro80_boost`):** barra pressione turbo in BAR con picchi arancio/rosso.

### Moderne & Supercar
* **Arco RPM OLED + Marcia/Km/h (`modern_arc_rpm`):** quadrante circolare OLED con arco giri progressivo, marcia centrale, velocità e RPM.
* **Computer di Bordo Moderno (`modern_trip`):** consumo medio (`L/100KM`), autonomia stimata (`RANGE`) e temperatura motore.

### Analogici, Motore, Tempi & Vettura
* **Contagiri Analogico (`dial_rpm`)**, **Tachimetro Analogico (`dial_speed`)**, **Indicatore Benzina (`dial_fuel`)**, **Gomme TPMS a Colori (`tyres_visual`)**, **Testo / Nome Auto (`custom_label`)**, **Barra LED RPM 15 LED (`rpm_leds`)**, **Marcia (`gear`)**, **RPM (`rpm`)**, **Velocità (`speed`)**, **Tempo Giro Attuale / Best / Last**, **Live Delta (`delta`)**, **Posizione & Giro (`pos_lap`)**, **Carburante (`fuel`)**, **Batteria / ERS (`ers`)**, **Temperature Gomme Testo (`tyres`)**, **MAP (`engine_map`)**, **TC (`tc`)**, **ABS (`abs`)**, **Brake Bias (`bb`)**, **Banner Bandiera FIA (`flag`)**.

---

## 4. Pannello Proprietà Elemento (Colonna Destra)
Cliccando su qualsiasi widget nel piano centrale puoi personalizzarne:
* **Pagina Dashboard:** sposta l'elemento tra `Pagina 1`, `Pagina 2` e `Pagina 3`.
* **Forma Elemento:** Rettangolo / Box, Tondo con Lancetta (Analogico) o Tondo Digitale.
* **Stile Riquadro:** `GT3 Outline` (titolo sul bordo), `Racing GT3` (bordo superiore), `Vetro OLED Lucido` o `Standard`.
* **Etichetta, Testo Fisso, Font, Dimensione Testo, Colori, Opacità Sfondo, Effetto Neon e Blocca Posizione**.
* **Allineamento & Duplicazione:** centra in orizzontale (`Centra X`) o verticale (`Centra Y`), porta in primo piano/sfondo, duplica o elimina.

---

## 5. Test Offline con Simulatore Gara (`test_race_sim.py`)
Per provare dashboard ed esportazioni senza avviare un simulatore di guida:
```bash
python3 ~/OpenSimWheel-Linux-Bridge-/scripts/test_race_sim.py
```
Simula a 30 Hz un giro completo con rettilineo, staccata (picchi temperatura freni e intervento ABS), curva (forze G e temperature gomme IMO asimmetriche), uscita (intervento TC), cambi di TC/ABS/BB/MAP, consumo carburante e rotazione delle bandiere FIA.


## Novità v1.8.0 — Shift Flash, 4 Dischi Freno & Salvataggio Permanente

- **QR Code Nativo C++20 & Flash Cambiata:** Generatore QR code istantaneo nella finestra ImGui per collegare smartphone e tablet al volo (`/`, `/gt3`, `/hybrid`, `/studio`, `/laps`, `/timing`), **Flash Cambiata** configurabile sui bordi schermo (`>=94%` RPM), widget **4 Dischi Freno Termici** e salvataggio automatico doppio su disco e browser.
- **Native C++20 QR Code Generator & Shift Flash:** Instant scannable QR code inside the ImGui Pit-Wall window (for `/`, `/gt3`, `/hybrid`, `/studio`, `/laps`, `/timing`), configurable screen-edge **Shift Flash** (`>=94%` RPM), **4-Disc Thermal Brake** widget, and permanent dual disk+browser autosave.
