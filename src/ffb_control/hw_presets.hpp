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

// Copyright (C) 2026 Alex (OpenSimWheel)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ffb_engine.hpp"
#include "imgui.h"
#include <cstdlib>
#include <filesystem>
#include <string>

namespace osw_ffb {

inline void apply_hardware_preset(FfbEngine& engine, int preset_id,
                                  int& gain_pct, int& auto_pct,
                                  int& damper_pct, int& friction_pct, int& spring_pct) {
    if (preset_id == 0) {
        // PXN VD Series (36E6): Damper 0% per non saturare PID, Friction 4% anti-oscillazione da fermo
        gain_pct = 85; damper_pct = 0; friction_pct = 4; spring_pct = 0; auto_pct = 0;
    } else if (preset_id == 1) {
        // Direct Drive Standard (Moza, Simagic, Fanatec, Cammus)
        gain_pct = 85; damper_pct = 12; friction_pct = 5; spring_pct = 0; auto_pct = 0;
    } else {
        // Volanti a cinghia / ingranaggi (Logitech, Thrustmaster)
        gain_pct = 100; damper_pct = 5; friction_pct = 0; spring_pct = 0; auto_pct = 0;
    }
    engine.set_gain(gain_pct);
    engine.set_autocenter(auto_pct);
    engine.update_passive_effects(damper_pct, friction_pct, spring_pct);
}

inline void auto_detect_hardware_preset(FfbEngine& engine,
                                        int& gain_pct, int& auto_pct,
                                        int& damper_pct, int& friction_pct, int& spring_pct) {
    int idx = engine.selected_wheel_idx();
    if (idx < 0 || idx >= static_cast<int>(engine.devices().size())) return;
    const auto& dev = engine.devices()[idx];
    if (dev.vid == "36E6") {
        apply_hardware_preset(engine, 0, gain_pct, auto_pct, damper_pct, friction_pct, spring_pct);
    } else if (dev.vid == "046D" || dev.vid == "044F") {
        apply_hardware_preset(engine, 2, gain_pct, auto_pct, damper_pct, friction_pct, spring_pct);
    } else {
        apply_hardware_preset(engine, 1, gain_pct, auto_pct, damper_pct, friction_pct, spring_pct);
    }
}

inline void render_preset_buttons(FfbEngine& engine,
                                  int& gain_pct, int& auto_pct,
                                  int& damper_pct, int& friction_pct, int& spring_pct) {
    if (ImGui::SmallButton("Preset PXN VD")) {
        apply_hardware_preset(engine, 0, gain_pct, auto_pct, damper_pct, friction_pct, spring_pct);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Preset DD (Moza/Simagic)")) {
        apply_hardware_preset(engine, 1, gain_pct, auto_pct, damper_pct, friction_pct, spring_pct);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Preset Belt/Gear")) {
        apply_hardware_preset(engine, 2, gain_pct, auto_pct, damper_pct, friction_pct, spring_pct);
    }
    ImGui::Spacing();
}

inline void render_quick_setup_guide(const std::string& lang) {
    auto tr_g = [&](const char* it, const char* en, const char* de, const char* es, const char* fr) -> const char* {
        if (lang == "it") return it;
        if (lang == "de") return de;
        if (lang == "es") return es;
        if (lang == "fr") return fr;
        return en;
    };

    if (ImGui::TreeNode(tr_g(
        "Guida Setup Rapido (Frenata, Oscillazioni & FFB)",
        "Quick Setup Guide (Braking, Idle Oscillation & FFB)",
        "Schnell-Setup-Hilfe (Bremsen, Schwingen & FFB)",
        "Guia de Ajuste Rapido (Frenada, Oscilaciones y FFB)",
        "Guide Reglage Rapide (Freinage, Oscillations & FFB)"))) {
        ImGui::TextWrapped("%s", tr_g(
            "- Saltellamento in frenata: abbassa ABS/Slip in gioco a 10-15% e alza FFB Smoothing di 2 tacche.\n"
            "- Oscillazioni da fermo ai box: tieni Attrito (Friction) a 3-5% e Vibrazione Motore in gioco a 0%.\n"
            "- Sterzo leggero su PXN VD: lascia Smorzamento (Damper) a 0% e regola solo Forza FFB (Gain).",
            "- Braking judder/hopping: lower in-game ABS/Slip effects to 10-15% and raise FFB Smoothing by 2 steps.\n"
            "- Idle oscillation in pits: keep Friction at 3-5% and set in-game Engine Vibration to 0%.\n"
            "- Light steering on PXN VD: keep Damper at 0% and adjust FFB Strength (Gain) only.",
            "- Bremsen-Ruckeln: ABS/Slip-Effekte im Spiel auf 10-15% senken und FFB-Smoothing um 2 Stufen erhoehen.\n"
            "- Stand-Schwingen in der Box: Friction auf 3-5% und Motorvibration im Spiel auf 0% setzen.\n"
            "- Leichtes Lenkgefuehl (PXN VD): Damper auf 0% lassen und nur FFB-Staerke (Gain) anpassen.",
            "- Rebotes al frenar: baja efectos ABS/Slip en el juego a 10-15% y sube FFB Smoothing 2 puntos.\n"
            "- Oscilaciones en boxes: pon Friction al 3-5% y Vibracion de Motor en el juego a 0%.\n"
            "- Direccion ligera en PXN VD: deja Damper en 0% y ajusta solo Fuerza FFB (Gain).",
            "- Sautillements au freinage : baissez ABS/Slip en jeu a 10-15% et montez FFB Smoothing de 2 crans.\n"
            "- Oscillations a l'arret : reglez Friction a 3-5% et Vibration Moteur en jeu a 0%.\n"
            "- Direction legere sur PXN VD : laissez Damper a 0% et reglez uniquement Force FFB (Gain)."
        ));
        ImGui::Spacing();
        if (ImGui::SmallButton(tr_g(
            "Apri Guida Completa Salvataggio Setup (.txt)",
            "Open Complete Setup Save Guide (.txt)",
            "Vollstaendige Setup-Speicheranleitung oeffnen (.txt)",
            "Abrir Guia Completa de Guardado de Setup (.txt)",
            "Ouvrir le Guide Complet de Sauvegarde (.txt)"))) {
            std::error_code ec;
            const char* home = std::getenv("HOME");
            std::string p1 = std::string(home ? home : ".") + "/.local/share/OpenSimWheel-FFB/GUIDA_SALVATAGGIO_SETUP.txt";
            std::string p2 = "GUIDA_SALVATAGGIO_SETUP.txt";
            std::string chosen = std::filesystem::exists(p1, ec) ? p1 : p2;
            std::string cmd = "xdg-open \"" + chosen + "\" >/dev/null 2>&1 &";
            int rc = std::system(cmd.c_str());
            (void)rc;
        }
        ImGui::TreePop();
    }
}

} // namespace osw_ffb
