#pragma once
#include "imgui.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace osw::theme {

inline void prepare_centered_glfw() {
#ifndef _WIN32
#ifdef GLFW_PLATFORM
#ifdef GLFW_PLATFORM_X11
    glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
#endif
#endif
#endif
}

inline void center_window(GLFWwindow* win, int w, int h) {
    if (!win) return;
    if (GLFWmonitor* mon = glfwGetPrimaryMonitor()) {
        if (const GLFWvidmode* mode = glfwGetVideoMode(mon)) {
            if (mode->width > w && mode->height > h) {
                glfwSetWindowPos(win, (mode->width - w) / 2, (mode->height - h) / 2);
            }
        }
    }
}

inline void text_centered(const char* txt, ImVec4 col = ImVec4(0.92f, 0.96f, 1.0f, 1.0f)) {
    const float avail = ImGui::GetContentRegionAvail().x;
    const float tw = ImGui::CalcTextSize(txt).x;
    if (tw < avail) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - tw) * 0.5f);
    ImGui::TextColored(col, "%s", txt);
}

inline void load_crisp_font(float size_px = 23.0f) {
    // Porta tutti i font dell'interfaccia a minimo 23px per massima leggibilità
    const float final_px = std::max(size_px * 1.18f, 23.0f);
    ImGuiIO& io = ImGui::GetIO();
    const char* candidates[] = {
#ifdef _WIN32
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "C:\\Windows\\Fonts\\arial.ttf",
#else
        "/usr/share/fonts/google-noto/NotoSans-Medium.ttf",
        "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/google-noto-vf/NotoSans[wght].ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf"
#endif
    };
    for (const char* path : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            ImFontConfig cfg{};
            cfg.OversampleH = 3;
            cfg.OversampleV = 3;
            io.Fonts->AddFontFromFileTTF(path, final_px, &cfg, io.Fonts->GetGlyphRangesDefault());
            return;
        }
    }
    io.FontGlobalScale = 1.65f;
    io.Fonts->AddFontDefault();
}

inline void apply_cockpit_3d() {
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding    = 10.0f;
    s.ChildRounding     = 10.0f;
    s.FrameRounding     = 7.0f;
    s.GrabRounding      = 7.0f;
    s.PopupRounding     = 8.0f;
    s.WindowBorderSize  = 1.2f;
    s.ChildBorderSize   = 1.2f;
    s.FrameBorderSize   = 1.0f;
    s.WindowPadding     = ImVec2(18.0f, 16.0f);
    s.FramePadding      = ImVec2(12.0f, 8.0f);
    s.ItemSpacing       = ImVec2(10.0f, 10.0f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = ImVec4(0.042f, 0.055f, 0.078f, 1.00f);
    c[ImGuiCol_ChildBg]          = ImVec4(0.068f, 0.086f, 0.120f, 0.96f);
    c[ImGuiCol_PopupBg]          = ImVec4(0.060f, 0.078f, 0.112f, 0.98f);
    c[ImGuiCol_Border]           = ImVec4(0.00f,  0.74f,  0.94f,  0.42f);
    c[ImGuiCol_FrameBg]          = ImVec4(0.11f,  0.14f,  0.20f,  1.00f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.16f,  0.22f,  0.32f,  1.00f);
    c[ImGuiCol_Button]           = ImVec4(0.13f,  0.19f,  0.28f,  1.00f);
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.00f,  0.66f,  0.88f,  1.00f);
    c[ImGuiCol_ButtonActive]     = ImVec4(0.00f,  0.82f,  0.98f,  1.00f);
    c[ImGuiCol_SliderGrab]       = ImVec4(0.00f,  0.90f,  1.00f,  1.00f);
    c[ImGuiCol_CheckMark]        = ImVec4(0.15f,  0.95f,  0.55f,  1.00f);
}

inline void push_primary_button() {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.04f, 0.56f, 0.34f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.06f, 0.70f, 0.42f, 1.00f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.08f, 0.82f, 0.50f, 1.00f));
}

inline void pop_primary_button() {
    ImGui::PopStyleColor(3);
}

inline void draw_cockpit_banner(const char* title, const char* subtitle, bool active_led = true) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 68.0f;

    dl->AddRectFilledMultiColor(
        p, ImVec2(p.x + w, p.y + h),
        IM_COL32(22, 35, 56, 255), IM_COL32(14, 24, 42, 255),
        IM_COL32(10, 16, 26, 255), IM_COL32(14, 22, 36, 255)
    );
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), IM_COL32(0, 210, 245, 110), 9.0f, 0, 1.5f);

    // Bandiera a scacchi + Tricolore
    const float sq = 5.5f;
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            const ImU32 col = ((r + c) % 2 == 0) ? IM_COL32(245, 248, 252, 240) : IM_COL32(24, 30, 42, 240);
            dl->AddRectFilled(
                ImVec2(p.x + 14.0f + static_cast<float>(c) * sq, p.y + 14.0f + static_cast<float>(r) * sq),
                ImVec2(p.x + 14.0f + static_cast<float>(c + 1) * sq, p.y + 14.0f + static_cast<float>(r + 1) * sq),
                col
            );
        }
    }
    const float tx = p.x + 42.0f;
    dl->AddRectFilled(ImVec2(tx, p.y + 14.0f), ImVec2(tx + 6.0f, p.y + 30.5f), IM_COL32(0, 190, 95, 255));
    dl->AddRectFilled(ImVec2(tx + 6.0f, p.y + 14.0f), ImVec2(tx + 12.0f, p.y + 30.5f), IM_COL32(245, 245, 245, 255));
    dl->AddRectFilled(ImVec2(tx + 12.0f, p.y + 14.0f), ImVec2(tx + 18.0f, p.y + 30.5f), IM_COL32(235, 48, 58, 255));

    ImFont* font = ImGui::GetFont();
    const float fsz = ImGui::GetFontSize();
    dl->AddText(font, fsz * 1.12f, ImVec2(p.x + 70.0f, p.y + 10.0f), IM_COL32(242, 248, 255, 255), title);
    dl->AddText(font, fsz * 0.92f, ImVec2(p.x + 70.0f, p.y + 38.0f), IM_COL32(56, 189, 248, 240), subtitle);

    // 5 LED di stato con effetto glow
    const float lx0 = p.x + w - 92.0f;
    for (int i = 0; i < 5; ++i) {
        const ImVec2 lp(lx0 + static_cast<float>(i) * 16.0f, p.y + 34.0f);
        dl->AddCircleFilled(lp, 8.5f, active_led ? IM_COL32(45, 235, 115, 55) : IM_COL32(235, 55, 55, 55), 16);
        dl->AddCircleFilled(lp, 5.2f, active_led ? IM_COL32(45, 240, 120, 255) : IM_COL32(240, 60, 60, 255), 16);
    }

    ImGui::Dummy(ImVec2(w, h + 6.0f));
}

inline void draw_steering_wheel_gauge(float angle_deg, float max_half_deg, float radius = 64.0f) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 center(p.x + radius + 8.0f, p.y + radius + 6.0f);

    // Corona esterna
    dl->AddCircle(center, radius, IM_COL32(30, 42, 62, 255), 48, 10.0f);
    dl->AddCircle(center, radius + 5.0f, IM_COL32(0, 195, 235, 130), 48, 1.5f);

    // Angolo in radianti (0 = in alto)
    constexpr float kPi = 3.14159265f;
    const float rad = (angle_deg - 90.0f) * (kPi / 180.0f);

    // Razze sinistra, destra e inferiore
    const float spoke_angles[3] = {rad + kPi * 0.5f, rad - kPi * 0.5f, rad + kPi};
    for (float sa : spoke_angles) {
        const ImVec2 p_end(center.x + std::cos(sa) * (radius - 4.0f),
                           center.y + std::sin(sa) * (radius - 4.0f));
        dl->AddLine(center, p_end, IM_COL32(55, 72, 98, 255), 7.0f);
    }

    // Mozzo centrale
    dl->AddCircleFilled(center, 18.0f, IM_COL32(18, 26, 40, 255), 24);
    dl->AddCircle(center, 18.0f, IM_COL32(0, 210, 245, 200), 24, 2.0f);

    // Tacca superiore gialla rotante (Top-Center Stripe)
    const ImVec2 stripe_in(center.x + std::cos(rad) * (radius - 6.0f),
                           center.y + std::sin(rad) * (radius - 6.0f));
    const ImVec2 stripe_out(center.x + std::cos(rad) * (radius + 6.0f),
                            center.y + std::sin(rad) * (radius + 6.0f));
    const bool over_lock = std::abs(angle_deg) >= max_half_deg;
    dl->AddLine(stripe_in, stripe_out, over_lock ? IM_COL32(245, 65, 65, 255) : IM_COL32(250, 210, 25, 255), 6.0f);

    // Testo gradi sotto il mozzo
    char deg_txt[32];
    std::snprintf(deg_txt, sizeof(deg_txt), "%+.1f deg", static_cast<double>(angle_deg));
    const ImVec2 ts = ImGui::CalcTextSize(deg_txt);
    dl->AddText(ImVec2(center.x - ts.x * 0.5f, center.y + radius + 10.0f), IM_COL32(240, 248, 255, 255), deg_txt);

    ImGui::Dummy(ImVec2((radius + 8.0f) * 2.0f, (radius + 18.0f) * 2.0f));
}

} // namespace osw::theme
