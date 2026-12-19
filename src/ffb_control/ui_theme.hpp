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
#include <filesystem>

namespace osw_ffb {

inline void setup_crisp_fonts_and_style(float font_px = 19.0f) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();

    const char* font_candidates[] = {
        "/usr/share/fonts/google-noto/NotoSans-Medium.ttf",
        "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"
    };

    ImFontConfig cfg{};
    cfg.OversampleH = 3;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = true;

    bool loaded = false;
    std::error_code ec;
    for (const char* path : font_candidates) {
        if (std::filesystem::exists(path, ec)) {
            if (io.Fonts->AddFontFromFileTTF(path, font_px, &cfg) != nullptr) {
                loaded = true;
                break;
            }
        }
    }
    if (!loaded) {
        ImFontConfig def_cfg{};
        def_cfg.SizePixels = font_px;
        io.Fonts->AddFontDefault(&def_cfg);
    }

    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 8.0f;
    st.FrameRounding = 6.0f;
    st.GrabRounding = 6.0f;
    st.FramePadding = ImVec2(10.0f, 6.0f);
    st.ItemSpacing = ImVec2(8.0f, 7.0f);
}

inline void center_next_block(float block_width) {
    float avail = ImGui::GetContentRegionAvail().x;
    if (avail > block_width) {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - block_width) * 0.5f);
    }
}

inline void text_colored_centered(const ImVec4& col, const char* text) {
    float tw = ImGui::CalcTextSize(text).x;
    center_next_block(tw);
    ImGui::TextColored(col, "%s", text);
}

inline void text_centered(const char* text) {
    float tw = ImGui::CalcTextSize(text).x;
    center_next_block(tw);
    ImGui::Text("%s", text);
}

} // namespace osw_ffb
