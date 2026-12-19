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

#include "imgui.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>

namespace osw_ffb {

class UpdateChecker {
public:
    explicit UpdateChecker(std::string current_ver) : current_version_(std::move(current_ver)) {}

    void start_async_check() {
        if (started_.exchange(true)) return;
        std::thread([this]() {
            FILE* fp = popen("curl -fsSL --max-time 4 -H \"User-Agent: OpenSimWheel-FFB-Control\" "
                             "\"https://github.com\" 2>/dev/null", "r");
            if (!fp) return;
            std::string json;
            char buf[512];
            while (size_t n = std::fread(buf, 1, sizeof(buf), fp)) json.append(buf, n);
            pclose(fp);

            size_t pos = json.find("\"tag_name\"");
            if (pos == std::string::npos) return;
            size_t q1 = json.find('"', pos + 10);
            if (q1 == std::string::npos) return;
            size_t q2 = json.find('"', q1 + 1);
            if (q2 == std::string::npos) return;

            std::string latest = json.substr(q1 + 1, q2 - q1 - 1);
            if (is_newer(latest, current_version_)) {
                std::lock_guard<std::mutex> lk(mtx_);
                latest_version_ = latest;
                update_available_.store(true);
            }
        }).detach();
    }

    void render_badge(const std::string& lang) const {
        if (!update_available_.load()) return;
        std::string ver;
        {
            std::lock_guard<std::mutex> lk(mtx_);
            ver = latest_version_;
        }
        const char* prefix = "AGGIORNA";
        if (lang == "en") prefix = "UPDATE";
        else if (lang == "de") prefix = "UPDATE";
        else if (lang == "es") prefix = "ACTUALIZAR";
        else if (lang == "fr") prefix = "MISE A JOUR";

        char label[64];
        std::snprintf(label, sizeof(label), "%s: %s", prefix, ver.c_str());

        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.08f, 0.68f, 0.34f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.12f, 0.82f, 0.42f, 1.0f));
        if (ImGui::SmallButton(label)) {
            int rc = std::system("xdg-open \"https://github.com\" >/dev/null 2>&1 &");
            (void)rc;
        }
        ImGui::PopStyleColor(2);
    }

private:
    static std::tuple<int, int, int> parse_semver(const std::string& s) {
        int maj = 0, min = 0, pat = 0;
        const char* p = s.c_str();
        if (*p == 'v' || *p == 'V') ++p;
        std::sscanf(p, "%d.%d.%d", &maj, &min, &pat);
        return {maj, min, pat};
    }

    static bool is_newer(const std::string& latest, const std::string& current) {
        return parse_semver(latest) > parse_semver(current);
    }

    std::string current_version_;
    std::atomic<bool> started_{false};
    std::atomic<bool> update_available_{false};
    mutable std::mutex mtx_;
    std::string latest_version_;
};

} // namespace osw_ffb
