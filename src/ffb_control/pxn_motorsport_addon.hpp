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

#pragma once
#include "imgui.h"
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace pxn_addon {

struct AutoCenterState {
    bool running = false;
    int phase = 0;
    double start_time = 0.0;
    int spring_id = -1;
};

template <typename StateT, typename SendFn, typename LogFn, typename SaveFn>
inline void write_pxn_hardware_center(StateT& st, SendFn send_hid_ctrl, LogFn add_log, SaveFn save_profile) {
    send_hid_ctrl(st, {0x23, 0x06, 0x01, 0x02, 0x01}, "SetHardwareCenter");
    usleep(40000);
    send_hid_ctrl(st, {0xFD, 0x02, 0x00, 0x00}, "CommitHardwareCenter");
    st.center_offset = 0.0f;
    st.steer_norm = 0.0f;
    save_profile(st, "profile.ini");
    add_log(st, "[HW-OK] Zero hardware scritto su flash PXN VD10 (0.0 deg nativo)");
}

template <typename StateT, typename SendFn, typename LogFn>
inline void write_pxn_hardware_angle(StateT& st, int degrees, SendFn send_hid_ctrl, LogFn add_log) {
    int deg = (degrees < 180) ? 180 : (degrees > 1440 ? 1440 : degrees);
    uint8_t lo = static_cast<uint8_t>(deg & 0xFF);
    uint8_t hi = static_cast<uint8_t>((deg >> 8) & 0xFF);
    uint8_t force_pct = static_cast<uint8_t>(st.max_torque_cap < 10 ? 10 : (st.max_torque_cap > 100 ? 100 : st.max_torque_cap));
    send_hid_ctrl(st, {0x41, 0xE0, 0x09, lo, hi, force_pct, 0x64, 0x64, 0x64, 0x64, 0x64},
                  "SetHWAngle_" + std::to_string(deg));
    add_log(st, "[HW-OK] Fine-corsa motore impostato a " + std::to_string(deg) + " deg");
}

template <typename StateT, typename LogFn>
inline void start_auto_center_sequence(StateT& st, AutoCenterState& ac, LogFn add_log) {
    if (st.event_fd < 0) { add_log(st, "[ERR] Base non connessa per auto-centratura"); return; }
    if (ac.spring_id >= 0) {
        struct input_event stop{};
        stop.type = EV_FF; stop.code = static_cast<uint16_t>(ac.spring_id); stop.value = 0;
        ::write(st.event_fd, &stop, sizeof(stop));
        ::ioctl(st.event_fd, EVIOCRMFF, ac.spring_id);
        ac.spring_id = -1;
    }
    struct ff_effect eff{};
    eff.id = -1; eff.type = FF_SPRING; eff.direction = 0x4000; eff.replay.length = 2200;
    eff.u.condition[0].right_saturation = 0x5500; eff.u.condition[0].left_saturation = 0x5500;
    eff.u.condition[0].right_coeff = 0x4200; eff.u.condition[0].left_coeff = 0x4200;
    eff.u.condition[0].deadband = 0x0008; eff.u.condition[0].center = 0;

    if (::ioctl(st.event_fd, EVIOCSFF, &eff) >= 0) {
        ac.spring_id = eff.id;
        struct input_event play{};
        play.type = EV_FF; play.code = static_cast<uint16_t>(ac.spring_id); play.value = 1;
        ::write(st.event_fd, &play, sizeof(play));
        ac.running = true; ac.phase = 1; ac.start_time = ImGui::GetTime();
        add_log(st, "[AUTO] Riporto la corona al centro meccanico...");
    }
}

template <typename StateT, typename SendFn, typename LogFn, typename SaveFn>
inline void update_auto_center_sequence(StateT& st, AutoCenterState& ac, SendFn send_hid_ctrl, LogFn add_log, SaveFn save_profile) {
    if (!ac.running) return;
    double elapsed = ImGui::GetTime() - ac.start_time;
    if (ac.phase == 1 && elapsed >= 1.8) {
        if (ac.spring_id >= 0 && st.event_fd >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(ac.spring_id); stop.value = 0;
            ::write(st.event_fd, &stop, sizeof(stop));
            ::ioctl(st.event_fd, EVIOCRMFF, ac.spring_id);
            ac.spring_id = -1;
        }
        ac.phase = 2; ac.start_time = ImGui::GetTime();
    } else if (ac.phase == 2 && elapsed >= 0.15) {
        write_pxn_hardware_center(st, send_hid_ctrl, add_log, save_profile);
        ac.running = false; ac.phase = 0;
    }
}

inline void draw_racing_header_art(ImDrawList* dl, ImVec2 pos, float width, bool connected) {
    float sq = 5.0f;
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 6; ++c) {
            ImU32 col = ((r + c) % 2 == 0) ? IM_COL32(235, 240, 248, 220) : IM_COL32(25, 30, 40, 220);
            dl->AddRectFilled(ImVec2(pos.x + c * sq, pos.y + r * sq), ImVec2(pos.x + (c + 1) * sq, pos.y + (r + 1) * sq), col);
        }
    }
    float tx = pos.x + 36.0f;
    dl->AddRectFilled(ImVec2(tx, pos.y), ImVec2(tx + 8, pos.y + 15), IM_COL32(0, 180, 90, 240));
    dl->AddRectFilled(ImVec2(tx + 8, pos.y), ImVec2(tx + 16, pos.y + 15), IM_COL32(245, 245, 245, 240));
    dl->AddRectFilled(ImVec2(tx + 16, pos.y), ImVec2(tx + 24, pos.y + 15), IM_COL32(225, 45, 55, 240));

    float lx0 = pos.x + width - 95.0f;
    dl->AddRectFilled(ImVec2(lx0 - 4, pos.y - 1), ImVec2(lx0 + 78, pos.y + 16), IM_COL32(15, 18, 24, 240), 4.0f);
    for (int i = 0; i < 5; ++i) {
        ImVec2 lc(lx0 + 7.0f + i * 15.0f, pos.y + 7.5f);
        dl->AddCircleFilled(lc, 5.2f, connected ? IM_COL32(40, 240, 110, 255) : IM_COL32(240, 50, 50, 255), 16);
    }
}

inline void draw_live_gt_car_telemetry(float steer_norm, int range_deg) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, h = 112.0f;

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(16, 20, 27, 255), 8.0f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), IM_COL32(0, 190, 225, 110), 8.0f, 0, 1.5f);

    float stripe_w = 18.0f;
    for (int i = 0; i < static_cast<int>(w / stripe_w); ++i) {
        ImU32 curb = (i % 2 == 0) ? IM_COL32(210, 40, 50, 210) : IM_COL32(235, 240, 245, 210);
        dl->AddRectFilled(ImVec2(p.x + i * stripe_w + 4, p.y + 3), ImVec2(p.x + (i + 1) * stripe_w, p.y + 7), curb);
        dl->AddRectFilled(ImVec2(p.x + i * stripe_w + 4, p.y + h - 7), ImVec2(p.x + (i + 1) * stripe_w, p.y + h - 3), curb);
    }

    float cy = p.y + h * 0.5f;
    for (float x = p.x + 14; x < p.x + w - 20; x += 26.0f)
        dl->AddLine(ImVec2(x, cy), ImVec2(x + 13.0f, cy), IM_COL32(70, 85, 105, 130), 2.0f);

    ImVec2 cc(p.x + w * 0.5f, cy);
    float wheel_angle = steer_norm * 0.58f;
    auto draw_wheel = [&](ImVec2 wc, float ang) {
        float hw = 13.0f, hh = 5.5f, ca = std::cos(ang), sa = std::sin(ang);
        ImVec2 pts[4] = {
            ImVec2(wc.x + (-hw * ca + hh * sa), wc.y + (-hw * sa - hh * ca)),
            ImVec2(wc.x + ( hw * ca + hh * sa), wc.y + ( hw * sa - hh * ca)),
            ImVec2(wc.x + ( hw * ca - hh * sa), wc.y + ( hw * sa + hh * ca)),
            ImVec2(wc.x + (-hw * ca - hh * sa), wc.y + (-hw * sa + hh * ca))
        };
        dl->AddQuadFilled(pts[0], pts[1], pts[2], pts[3], IM_COL32(25, 28, 34, 255));
        dl->AddQuad(pts[0], pts[1], pts[2], pts[3], IM_COL32(0, 229, 255, 220), 1.5f);
    };

    dl->AddLine(ImVec2(cc.x - 34, cc.y - 24), ImVec2(cc.x - 34, cc.y + 24), IM_COL32(110, 125, 145, 255), 2.5f);
    dl->AddLine(ImVec2(cc.x + 34, cc.y - 24), ImVec2(cc.x + 34, cc.y + 24), IM_COL32(110, 125, 145, 255), 2.5f);
    draw_wheel(ImVec2(cc.x - 34, cc.y - 25), 0.0f); draw_wheel(ImVec2(cc.x - 34, cc.y + 25), 0.0f);
    draw_wheel(ImVec2(cc.x + 34, cc.y - 25), wheel_angle); draw_wheel(ImVec2(cc.x + 34, cc.y + 25), wheel_angle);

    ImVec2 body[6] = {
        ImVec2(cc.x - 54, cc.y - 16), ImVec2(cc.x + 28, cc.y - 18), ImVec2(cc.x + 58, cc.y - 10),
        ImVec2(cc.x + 58, cc.y + 10), ImVec2(cc.x + 28, cc.y + 18), ImVec2(cc.x - 54, cc.y + 16)
    };
    dl->AddConvexPolyFilled(body, 6, IM_COL32(0, 155, 195, 235));
    dl->AddPolyline(body, 6, IM_COL32(140, 245, 255, 255), ImDrawFlags_Closed, 1.8f);

    ImVec2 cockpit[4] = { ImVec2(cc.x - 16, cc.y - 11), ImVec2(cc.x + 18, cc.y - 10), ImVec2(cc.x + 18, cc.y + 10), ImVec2(cc.x - 16, cc.y + 11) };
    dl->AddQuadFilled(cockpit[0], cockpit[1], cockpit[2], cockpit[3], IM_COL32(15, 20, 28, 250));
    dl->AddRectFilled(ImVec2(cc.x - 62, cc.y - 21), ImVec2(cc.x - 54, cc.y + 21), IM_COL32(225, 45, 55, 255), 2.0f);
    dl->AddLine(ImVec2(cc.x + 22, cc.y - 2), ImVec2(cc.x + 54, cc.y - 2), IM_COL32(0, 210, 100, 255), 2.0f);
    dl->AddLine(ImVec2(cc.x + 22, cc.y),     ImVec2(cc.x + 54, cc.y),     IM_COL32(250, 250, 250, 255), 2.0f);
    dl->AddLine(ImVec2(cc.x + 22, cc.y + 2), ImVec2(cc.x + 54, cc.y + 2), IM_COL32(235, 50, 60, 255), 2.0f);

    char lbl[48];
    std::snprintf(lbl, sizeof(lbl), "ASSETTI GT | RANGE HW: %d°", range_deg);
    dl->AddText(ImVec2(p.x + 12, p.y + 11), IM_COL32(170, 225, 245, 220), lbl);
    ImGui::Dummy(ImVec2(w, h + 4));
}

} // namespace pxn_addon

namespace pxn_theme_modern {

inline void apply_modern_cockpit_theme() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 14.0f;
    s.ChildRounding     = 14.0f;
    s.FrameRounding     = 10.0f;
    s.PopupRounding     = 10.0f;
    s.ScrollbarRounding = 10.0f;
    s.GrabRounding      = 10.0f;
    s.TabRounding       = 10.0f;

    s.WindowBorderSize  = 1.5f;
    s.ChildBorderSize   = 1.5f;
    s.FrameBorderSize   = 1.0f;
    s.TabBorderSize     = 1.0f;

    s.WindowPadding     = ImVec2(14.0f, 14.0f);
    s.FramePadding      = ImVec2(12.0f, 8.0f);
    s.ItemSpacing       = ImVec2(10.0f, 10.0f);
    s.GrabMinSize       = 16.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = ImVec4(0.045f, 0.055f, 0.075f, 1.00f);
    c[ImGuiCol_ChildBg]          = ImVec4(0.075f, 0.092f, 0.125f, 0.96f);
    c[ImGuiCol_Border]           = ImVec4(0.00f,  0.65f,  0.85f,  0.35f);
    c[ImGuiCol_BorderShadow]     = ImVec4(0.00f,  0.00f,  0.00f,  0.55f);

    c[ImGuiCol_FrameBg]          = ImVec4(0.11f,  0.14f,  0.19f,  1.00f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.15f,  0.20f,  0.28f,  1.00f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.18f,  0.25f,  0.35f,  1.00f);

    c[ImGuiCol_Button]           = ImVec4(0.12f,  0.17f,  0.24f,  1.00f);
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.00f,  0.62f,  0.82f,  1.00f);
    c[ImGuiCol_ButtonActive]     = ImVec4(0.00f,  0.78f,  0.95f,  1.00f);

    c[ImGuiCol_Tab]              = ImVec4(0.09f,  0.12f,  0.17f,  1.00f);
    c[ImGuiCol_TabHovered]       = ImVec4(0.00f,  0.58f,  0.78f,  0.90f);
    c[ImGuiCol_TabActive]        = ImVec4(0.00f,  0.68f,  0.88f,  1.00f);

    c[ImGuiCol_SliderGrab]       = ImVec4(0.00f,  0.92f,  1.00f,  1.00f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.35f,  0.98f,  1.00f,  1.00f);
    c[ImGuiCol_Separator]        = ImVec4(0.00f,  0.70f,  0.90f,  0.25f);
}

// Disegna effetto "bombatura 3D / riflesso vetro" su un pannello esistente
inline void draw_panel_bevel_3d(ImVec2 p_min, ImVec2 p_max, float rounding = 14.0f) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Riflesso luminoso morbido nella parte alta del pannello (effetto bombato 3D)
    float h_gloss = (p_max.y - p_min.y) * 0.28f;
    if (h_gloss > 48.0f) h_gloss = 48.0f;
    dl->AddRectFilledMultiColor(
        ImVec2(p_min.x + 2.0f, p_min.y + 1.5f),
        ImVec2(p_max.x - 2.0f, p_min.y + h_gloss),
        IM_COL32(255, 255, 255, 26),
        IM_COL32(255, 255, 255, 26),
        IM_COL32(255, 255, 255, 0),
        IM_COL32(255, 255, 255, 0)
    );
    // Ombra interna inferiore per profondità
    dl->AddRectFilledMultiColor(
        ImVec2(p_min.x + 2.0f, p_max.y - 26.0f),
        ImVec2(p_max.x - 2.0f, p_max.y - 1.5f),
        IM_COL32(0, 0, 0, 0),
        IM_COL32(0, 0, 0, 0),
        IM_COL32(0, 0, 0, 75),
        IM_COL32(0, 0, 0, 75)
    );
    // Bordo esterno ciano satinato + filetto luce superiore
    dl->AddRect(p_min, p_max, IM_COL32(0, 210, 245, 70), rounding, 0, 1.5f);
    dl->AddLine(ImVec2(p_min.x + rounding, p_min.y + 1.0f),
                ImVec2(p_max.x - rounding, p_min.y + 1.0f),
                IM_COL32(180, 245, 255, 110), 1.2f);
}

// Sfondo sfumato carbonio/blu notte per la finestra principale
inline void draw_cockpit_backdrop(ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilledMultiColor(
        ImVec2(0, 0), size,
        IM_COL32(14, 20, 30, 255),
        IM_COL32(10, 15, 24, 255),
        IM_COL32(6, 9, 14, 255),
        IM_COL32(8, 12, 18, 255)
    );
    // Fascia header bombata in alto
    dl->AddRectFilledMultiColor(
        ImVec2(12, 10), ImVec2(size.x - 12, 56),
        IM_COL32(22, 34, 52, 230),
        IM_COL32(16, 26, 42, 230),
        IM_COL32(11, 17, 28, 230),
        IM_COL32(14, 22, 35, 230)
    );
    draw_panel_bevel_3d(ImVec2(12, 10), ImVec2(size.x - 12, 56), 12.0f);
}

} // namespace pxn_theme_modern
