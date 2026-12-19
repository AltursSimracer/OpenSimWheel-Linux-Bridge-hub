/*
 * OpenSimWheel HUB 2 - Telemetry & Direct Drive Control Suite
 * Copyright (C) 2026 AltursSimracer
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://gnu.org>.
 */

#include "ui/localization.hpp"

namespace telemetry::ui {

namespace {

constexpr UiStrings kStringsIT{
    "it", "IT - Italiano",
    "OpenSimWheel Linux Bridge",
    "MOTORE TELEMETRICO MOTORSPORT  |  CORE C++20 A BASSA LATENZA",
    "Inserisci IP e porte UDP (verranno salvati in config.ini) oppure lascia predefinito per l'auto-rilevamento.",
    "Lingua Interfaccia",
    "LiveDash Cablato (LAN)",
    "LiveDash Wi-Fi (WLAN)",
    "Non collegato",
    "IP del Display / Volante",
    "Porta UDP Destinazione Display",
    "Porta UDP Ascolto Gioco",
    "Soglia Cambiata LED (%)",
    "AVVIA TELEMETRIA",
    "Esci",
    "SPEGNI HUB",
    "AVVIA TEST LED (DEMO)",
    "FERMA TEST LED",
    "? Perche /dev/shm e Kernel",
    "INFORMATIVA OPEN SOURCE & ACCESSO TELEMETRIA (/dev/shm)",
    "OpenSimWheel Hub e' 100% Open Source (GPL-3.0) e non installa alcun plugin nei giochi.\n\n"
    "1. Perche' usa /dev/shm: i simulatori Windows avviati su Linux tramite Steam Proton (ACC, AC, LMU, iRacing, RRRE) "
    "scrivono la telemetria in tempo reale nella memoria condivisa locale (/dev/shm). Leggerla direttamente garantisce "
    "latenza zero (100Hz) senza modificare i file di gioco.\n\n"
    "2. Sicurezza Kernel: per giochi come rF2/LMU che usano la lettura diretta della memoria di processo, puoi sbloccare "
    "temporaneamente il parametro kernel (ptrace_scope=0) SOLO finche' l'Hub e' aperto. Alla chiusura dell'Hub, il sistema "
    "ripristina automaticamente la protezione standard.",
    "Non mostrare piu' questo avviso all'avvio",
    "ACCESSO MEMORIA SIMULATORI (/dev/shm & KERNEL)",
    "Stato Kernel: PROTETTO (ptrace_scope = 1)",
    "Stato Kernel: ABILITATO PER QUESTA SESSIONE (ptrace_scope = 0)",
    "Abilita Lettura Memoria (Solo Sessione Hub)",
    "Ripristina Protezione Kernel",
    "Modifica solo in RAM: viene annullata automaticamente alla chiusura dell'Hub.",
    "OSW PIT-WALL HUB ATTIVO",
    "Volante PXN VD10 / GT ONE: CONNESSO (SimHub Mode)",
    "Volante PXN VD10 / GT ONE: In ricerca...",
    "DASHBOARD WEB & QR CODE SMARTPHONE / TABLET",
    "Inquadra il QR Code con telefono o tablet sullo stesso Wi-Fi per aprire subito la telemetria live."
};

constexpr UiStrings kStringsEN{
    "en", "EN - English",
    "OpenSimWheel Linux Bridge",
    "MOTORSPORT TELEMETRY ENGINE  |  LOW-LATENCY C++20 CORE",
    "Enter IP and UDP ports (saved automatically in config.ini) or keep defaults for auto-detection.",
    "Interface Language",
    "Wired LiveDash (LAN)",
    "Wireless LiveDash (WLAN)",
    "Not connected",
    "Display / Wheel IP Address",
    "Destination UDP Port (Display)",
    "Listening UDP Port (Game)",
    "LED Shift Point (%)",
    "START TELEMETRY",
    "Exit",
    "SHUTDOWN HUB",
    "START LED TEST (DEMO)",
    "STOP LED TEST",
    "? Why /dev/shm & Kernel",
    "OPEN SOURCE NOTICE & TELEMETRY ACCESS (/dev/shm)",
    "OpenSimWheel Hub is 100% Open Source (GPL-3.0) and installs zero external game plugins.\n\n"
    "1. Why /dev/shm: Windows simulators running on Linux via Steam Proton (ACC, AC, LMU, iRacing, RRRE) "
    "write live telemetry into local Shared Memory (/dev/shm). Reading it directly ensures zero latency (100Hz) "
    "without altering game files.\n\n"
    "2. Kernel Safety: for games like rF2/LMU requiring process memory read, you can temporarily unlock the kernel "
    "parameter (ptrace_scope=0) ONLY while the Hub is running. Closing the Hub automatically restores default protection.",
    "Do not show this notice again on startup",
    "SIMULATOR MEMORY ACCESS (/dev/shm & KERNEL)",
    "Kernel Status: PROTECTED (ptrace_scope = 1)",
    "Kernel Status: ENABLED FOR THIS SESSION (ptrace_scope = 0)",
    "Enable Memory Read (Hub Session Only)",
    "Restore Kernel Protection",
    "RAM-only change: automatically reverted when you close the Hub.",
    "OSW PIT-WALL HUB ACTIVE",
    "PXN VD10 / GT ONE Wheel: CONNECTED (SimHub Mode)",
    "PXN VD10 / GT ONE Wheel: Scanning...",
    "WEB DASHBOARD & PHONE / TABLET QR CODE",
    "Scan the QR Code with your phone or tablet on the same Wi-Fi to open the live dashboard."
};

constexpr UiStrings kStringsDE{
    "de", "DE - Deutsch",
    "OpenSimWheel Linux Bridge",
    "MOTORSPORT TELEMETRIE-ENGINE  |  C++20 ECHTZEIT-KERN",
    "IP und UDP-Ports eingeben (werden in config.ini gespeichert) oder Standardwerte fuer Auto-Erkennung lassen.",
    "Sprache",
    "LiveDash Kabel (LAN)",
    "LiveDash WLAN (Wi-Fi)",
    "Nicht verbunden",
    "Display / Lenkrad IP",
    "Ziel-UDP-Port (Display)",
    "Spiel-UDP-Port (Zuhoren)",
    "LED Schaltpunkt (%)",
    "TELEMETRIE STARTEN",
    "Beenden",
    "HUB AUSSCHALTEN",
    "LED-TEST STARTEN (DEMO)",
    "LED-TEST STOPPEN",
    "? Warum /dev/shm & Kernel",
    "OPEN-SOURCE-HINWEIS & TELEMETRIE-ZUGRIFF (/dev/shm)",
    "OpenSimWheel Hub ist 100% Open Source (GPL-3.0) und installiert keine Spiel-Plugins.\n\n"
    "1. Warum /dev/shm: Windows-Simulatoren unter Linux/Proton schreiben Telemetrie in den lokalen Shared Memory (/dev/shm).\n\n"
    "2. Kernel-Sicherheit: Der Kernel-Zugriff (ptrace_scope=0) wird NUR im RAM aktiviert, solange der Hub laeuft, "
    "und beim Beenden automatisch wieder geschuetzt.",
    "Diesen Hinweis beim Start nicht mehr anzeigen",
    "SIMULATOR-SPEICHERZUGRIFF (/dev/shm & KERNEL)",
    "Kernel-Status: GESCHUETZT (ptrace_scope = 1)",
    "Kernel-Status: AKTIV FUER DIESE SITZUNG (ptrace_scope = 0)",
    "Speicherzugriff aktivieren (Nur Hub-Sitzung)",
    "Kernel-Schutz wiederherstellen",
    "Nur im RAM: wird beim Schliessen des Hubs automatisch zurueckgesetzt.",
    "OSW PIT-WALL HUB AKTIV",
    "PXN VD10 / GT ONE Lenkrad: VERBUNDEN",
    "PXN VD10 / GT ONE Lenkrad: Suche...",
    "WEB DASHBOARD & SMARTPHONE QR-CODE",
    "Scannen Sie den QR-Code mit Ihrem Smartphone im selben WLAN."
};

constexpr UiStrings kStringsFR{
    "fr", "FR - Francais",
    "OpenSimWheel Linux Bridge",
    "MOTEUR TELEMETRIQUE MOTORSPORT  |  COEUR C++20",
    "Saisissez l'IP et les ports UDP (enregistres dans config.ini) ou laissez par defaut pour l'auto-detection.",
    "Langue de l'interface",
    "LiveDash Filaire (LAN)",
    "LiveDash Wi-Fi (WLAN)",
    "Non connecte",
    "IP du Volant / Ecran",
    "Port UDP Destination",
    "Port UDP Ecoute (Jeu)",
    "Seuil LED Changement (%)",
    "DEMARRER TELEMETRIE",
    "Quitter",
    "ETEINDRE LE HUB",
    "TEST LED (DEMO)",
    "ARRETER TEST LED",
    "? Pourquoi /dev/shm & Noyau",
    "NOTICE OPEN SOURCE & ACCES TELEMETRIE (/dev/shm)",
    "OpenSimWheel Hub est 100% Open Source (GPL-3.0) et n'installe aucun plugin dans les jeux.\n\n"
    "1. Pourquoi /dev/shm : les simulateurs Windows sous Linux/Proton ecrivent la telemetrie dans /dev/shm.\n\n"
    "2. Securite du Noyau : le parametre (ptrace_scope=0) est active UNIQUEMENT en RAM pendant l'execution du Hub "
    "et automatiquement restaure a la fermeture.",
    "Ne plus afficher cet avis au demarrage",
    "ACCES MEMOIRE SIMULATEURS (/dev/shm & NOYAU)",
    "Etat du Noyau : PROTEGE (ptrace_scope = 1)",
    "Etat du Noyau : ACTIVE POUR CETTE SESSION (ptrace_scope = 0)",
    "Activer lecture memoire (Session Hub uniquement)",
    "Restaurer protection du Noyau",
    "En RAM uniquement : annule automatiquement a la fermeture du Hub.",
    "OSW PIT-WALL HUB ACTIF",
    "Volant PXN VD10 / GT ONE : CONNECTE",
    "Volant PXN VD10 / GT ONE : Recherche...",
    "DASHBOARD WEB & QR CODE MOBILE",
    "Scannez le QR Code avec votre smartphone sur le meme Wi-Fi."
};

constexpr UiStrings kStringsES{
    "es", "ES - Espanol",
    "OpenSimWheel Linux Bridge",
    "MOTOR DE TELEMETRIA MOTORSPORT  |  NUCLEO C++20",
    "Introduce IP y puertos UDP (se guardan en config.ini) o deja por defecto para autodeteccion.",
    "Idioma de Interfaz",
    "LiveDash Cableado (LAN)",
    "LiveDash Wi-Fi (WLAN)",
    "No conectado",
    "IP del Volante / Pantalla",
    "Puerto UDP Destino",
    "Puerto UDP Escucha (Juego)",
    "Umbral LED Cambio (%)",
    "INICIAR TELEMETRIA",
    "Salir",
    "APAGAR HUB",
    "PROBAR LEDS (DEMO)",
    "DETENER PRUEBA LED",
    "? Por que /dev/shm y Kernel",
    "AVISO OPEN SOURCE Y ACCESO TELEMETRIA (/dev/shm)",
    "OpenSimWheel Hub es 100% Open Source (GPL-3.0) y no instala plugins externos en los juegos.\n\n"
    "1. Por que /dev/shm: los simuladores Windows bajo Linux/Proton escriben la telemetria en /dev/shm.\n\n"
    "2. Seguridad del Kernel: el acceso (ptrace_scope=0) se activa SOLO en RAM mientras el Hub esta abierto "
    "y se restaura automaticamente al cerrarlo.",
    "No volver a mostrar este aviso al iniciar",
    "ACCESO MEMORIA SIMULADORES (/dev/shm y KERNEL)",
    "Estado Kernel: PROTEGIDO (ptrace_scope = 1)",
    "Estado Kernel: HABILITADO PARA ESTA SESION (ptrace_scope = 0)",
    "Habilitar lectura de memoria (Solo sesion Hub)",
    "Restaurar proteccion del Kernel",
    "Solo en RAM: se revierte automaticamente al cerrar el Hub.",
    "OSW PIT-WALL HUB ACTIVO",
    "Volante PXN VD10 / GT ONE: CONECTADO",
    "Volante PXN VD10 / GT ONE: Buscando...",
    "DASHBOARD WEB Y CODIGO QR MOVIL",
    "Escanea el codigo QR con tu movil o tablet en el mismo Wi-Fi."
};

} // namespace

Language language_from_code(std::string_view code) noexcept {
    if (code == "en") return Language::EN;
    if (code == "de") return Language::DE;
    if (code == "fr") return Language::FR;
    if (code == "es") return Language::ES;
    return Language::IT;
}

const UiStrings& get_ui_strings(Language lang) noexcept {
    switch (lang) {
        case Language::EN: return kStringsEN;
        case Language::DE: return kStringsDE;
        case Language::FR: return kStringsFR;
        case Language::ES: return kStringsES;
        default:           return kStringsIT;
    }
}

} // namespace telemetry::ui
