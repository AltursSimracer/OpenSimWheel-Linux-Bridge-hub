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
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

namespace osw_ffb {

struct SessionSettings {
    int gain_pct = 85;
    int auto_pct = 0;
    int range_deg = 900;
    int damper_pct = 0;
    int friction_pct = 4;
    int spring_pct = 0;
    bool auto_switch_sim = true;
    std::string active_profile = "GT3_540";
    bool loaded_from_disk = false;
};

inline std::filesystem::path session_ini_path() {
    const char* home = std::getenv("HOME");
    return std::filesystem::path(home ? home : ".") / ".config/opensimwheel-ffb/last_session.ini";
}

inline void save_session_settings(const SessionSettings& s) {
    std::error_code ec;
    auto p = session_ini_path();
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream out(p);
    if (!out.is_open()) return;
    out << "gain_pct=" << s.gain_pct << "\n"
        << "auto_pct=" << s.auto_pct << "\n"
        << "range_deg=" << s.range_deg << "\n"
        << "damper_pct=" << s.damper_pct << "\n"
        << "friction_pct=" << s.friction_pct << "\n"
        << "spring_pct=" << s.spring_pct << "\n"
        << "auto_switch_sim=" << (s.auto_switch_sim ? 1 : 0) << "\n"
        << "active_profile=" << s.active_profile << "\n";
}

inline bool load_session_settings(SessionSettings& s) {
    std::ifstream in(session_ini_path());
    if (!in.is_open()) return false;
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        if (k == "gain_pct") s.gain_pct = std::clamp(std::atoi(v.c_str()), 0, 100);
        else if (k == "auto_pct") s.auto_pct = std::clamp(std::atoi(v.c_str()), 0, 100);
        else if (k == "range_deg") s.range_deg = std::clamp(std::atoi(v.c_str()), 180, 1440);
        else if (k == "damper_pct") s.damper_pct = std::clamp(std::atoi(v.c_str()), 0, 100);
        else if (k == "friction_pct") s.friction_pct = std::clamp(std::atoi(v.c_str()), 0, 100);
        else if (k == "spring_pct") s.spring_pct = std::clamp(std::atoi(v.c_str()), 0, 100);
        else if (k == "auto_switch_sim") s.auto_switch_sim = (std::atoi(v.c_str()) != 0);
        else if (k == "active_profile" && !v.empty()) s.active_profile = v;
    }
    s.loaded_from_disk = true;
    return true;
}

class SimAutoSwitcher {
public:
    void tick(FfbEngine& engine, bool enabled,
              int& gain_pct, int& auto_pct, int& range_deg,
              int& damper_pct, int& friction_pct, int& spring_pct,
              char* profile_buf, size_t profile_buf_sz) {
        if (!enabled) {
            last_detected_.clear();
            return;
        }
        if (++frame_div_ < 90) return; // Controlla ogni ~1.5s a 60 FPS
        frame_div_ = 0;

        std::string sim_profile;
        int target_deg = 0;
        if (!detect_simulator(sim_profile, target_deg)) {
            last_detected_.clear();
            return;
        }
        if (sim_profile == last_detected_) return;
        last_detected_ = sim_profile;

        std::snprintf(profile_buf, profile_buf_sz, "%s", sim_profile.c_str());
        if (engine.load_profile(sim_profile, gain_pct, auto_pct, range_deg, damper_pct, friction_pct, spring_pct)) {
            return;
        }
        if (target_deg > 0 && target_deg != range_deg) {
            range_deg = target_deg;
            engine.set_rotation_range(range_deg);
        }
    }

private:
    static bool detect_simulator(std::string& out_profile, int& out_deg) {
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator("/proc", ec)) {
            if (!entry.is_directory(ec)) continue;
            std::string pid_str = entry.path().filename().string();
            if (pid_str.empty() || !std::isdigit(static_cast<unsigned char>(pid_str[0]))) continue;

            std::ifstream comm_f(entry.path() / "comm");
            std::string comm;
            if (!std::getline(comm_f, comm)) continue;

            std::string cmdline;
            if (comm.find("wine") != std::string::npos || comm.find("proton") != std::string::npos || comm.size() >= 14) {
                std::ifstream cmd_f(entry.path() / "cmdline");
                std::getline(cmd_f, cmdline, '\0');
                for (int k = 0; k < 4; ++k) {
                    std::string arg;
                    if (std::getline(cmd_f, arg, '\0')) cmdline += " " + arg;
                }
            }
            std::string hay = comm + " " + cmdline;
            for (auto& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

            if (hay.find("f1_23") != std::string::npos || hay.find("f1_24") != std::string::npos || hay.find("f1_25") != std::string::npos) {
                out_profile = "F1_360"; out_deg = 360; return true;
            }
            if (hay.find("dirt2") != std::string::npos || hay.find("wrc.exe") != std::string::npos || hay.find("richardburnsrally") != std::string::npos || hay.find("beamng") != std::string::npos) {
                out_profile = "Rally_900"; out_deg = 900; return true;
            }
            if (hay.find("acc.exe") != std::string::npos || hay.find("ac2-win64") != std::string::npos ||
                hay.find("le mans ultimate") != std::string::npos || hay.find("rfactor2") != std::string::npos ||
                hay.find("rrre64") != std::string::npos || hay.find("acs.exe") != std::string::npos ||
                hay.find("projectmotorracing") != std::string::npos) {
                out_profile = "GT3_540"; out_deg = 540; return true;
            }
        }
        return false;
    }

    int frame_div_ = 0;
    std::string last_detected_;
};

} // namespace osw_ffb
