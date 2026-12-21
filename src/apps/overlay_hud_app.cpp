#include "osw/cockpit_theme.hpp"
#include "osw/dash_state.hpp"
#include "osw/i18n.hpp"
#include "osw/ini_config.hpp"
#include "osw/hub_http_client.hpp"
#include "osw/udp_socket.hpp"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include "osw/user_paths.hpp"
#include <string>
#include <string_view>
#include <vector>

namespace fs = std::filesystem;

namespace {

enum class HudWidgetType : int {
    CompactGearRpm = 0,
    PedalsAndSteer = 1,
    DeltaAndLaps = 2,
    TyresAndBrakes = 3,
    SpotterRadar = 4,
    FuelStrategy = 5,
    FlagsAndElec = 6
};

struct HudWidget {
    HudWidgetType type{HudWidgetType::CompactGearRpm};
    std::string id_key;
    std::string title;
    bool enabled{true};
    float x{100.0f};
    float y{100.0f};
    float w{220.0f};
    float h{90.0f};
};

struct HudProfile {
    std::string name{"GT3_Race_HUD"};
    float bg_alpha{0.78f};
    std::vector<HudWidget> widgets;

    static HudProfile make_default() {
        HudProfile p{};
        p.widgets = {
            {HudWidgetType::CompactGearRpm, "gear_rpm", "GEAR / RPM / SPEED", true, 540.0f,  24.0f, 260.0f,  86.0f},
            {HudWidgetType::DeltaAndLaps,   "delta",    "DELTA & LAP TIMING", true, 540.0f, 118.0f, 260.0f,  78.0f},
            {HudWidgetType::SpotterRadar,   "spotter",  "PROXIMITY SPOTTER",  true, 520.0f, 260.0f, 300.0f,  70.0f},
            {HudWidgetType::PedalsAndSteer, "inputs",   "PEDALS & STEER",     true, 460.0f, 560.0f, 240.0f,  95.0f},
            {HudWidgetType::TyresAndBrakes, "tyres",    "TYRES & BRAKES",     true, 980.0f, 520.0f, 250.0f, 135.0f},
            {HudWidgetType::FuelStrategy,   "fuel",     "FUEL STRATEGY",      true,  40.0f, 520.0f, 210.0f,  95.0f},
            {HudWidgetType::FlagsAndElec,   "elec",     "FLAGS / TC / ABS",   true,  40.0f, 415.0f, 210.0f,  95.0f}
        };
        return p;
    }

    bool save(const fs::path& path) const {
        osw::IniConfig ini;
        ini.set("HUD", "name", name);
        char abuf[16];
        std::snprintf(abuf, sizeof(abuf), "%.2f", static_cast<double>(bg_alpha));
        ini.set("HUD", "bg_alpha", abuf);
        for (const auto& w : widgets) {
            ini.set(w.id_key, "enabled", w.enabled ? "1" : "0");
            ini.set(w.id_key, "x", std::to_string(static_cast<int>(w.x)));
            ini.set(w.id_key, "y", std::to_string(static_cast<int>(w.y)));
            ini.set(w.id_key, "w", std::to_string(static_cast<int>(w.w)));
            ini.set(w.id_key, "h", std::to_string(static_cast<int>(w.h)));
        }
        return ini.save(path.string());
    }

    bool load(const fs::path& path) {
        osw::IniConfig ini;
        if (!ini.load(path.string())) return false;
        name = ini.get("HUD", "name", path.stem().string());
        try { bg_alpha = std::clamp(std::stof(ini.get("HUD", "bg_alpha", "0.78")), 0.15f, 1.0f); }
        catch (...) { bg_alpha = 0.78f; }
        for (auto& w : widgets) {
            if (!ini.has_section(w.id_key)) continue;
            w.enabled = ini.get_bool(w.id_key, "enabled", w.enabled);
            w.x = static_cast<float>(ini.get_int(w.id_key, "x", static_cast<int>(w.x)));
            w.y = static_cast<float>(ini.get_int(w.id_key, "y", static_cast<int>(w.y)));
            w.w = static_cast<float>(ini.get_int(w.id_key, "w", static_cast<int>(w.w)));
            w.h = static_cast<float>(ini.get_int(w.id_key, "h", static_cast<int>(w.h)));
        }
        return true;
    }
};

[[nodiscard]] fs::path resolve_root_dir(const char* argv0) {
    std::error_code ec;
    fs::path exe = fs::weakly_canonical(argv0 ? argv0 : ".", ec);
    fs::path dir = exe.has_parent_path() ? exe.parent_path() : fs::current_path();
    for (int i = 0; i < 3; ++i) {
        if (fs::exists(dir / "config.ini", ec) || fs::exists(dir / "lang", ec)) return dir;
        if (dir.has_parent_path()) dir = dir.parent_path();
    }
    return fs::current_path();
}

void update_sim_hud(osw::DashState& st, double t) {
    const double cyc = std::fmod(t, 10.0);
    const int g = std::clamp(static_cast<int>(cyc / 1.8) + 1, 1, 6);
    const double frac = std::fmod(cyc, 1.8) / 1.8;
    st.gear = std::to_string(g);
    st.max_rpm = 8500;
    st.rpm = static_cast<int>(4500.0 + frac * 3950.0);
    st.speed = static_cast<int>(82.0 + (g - 1) * 36.0 + frac * 34.0);
    st.delta_t = std::sin(t * 0.7) * 0.45;
    st.cur_lap = std::fmod(t, 92.0);
    st.best_lap = 90.812;
    st.throttle = (frac < 0.85) ? 100.0 : 0.0;
    st.brake = (frac >= 0.85) ? 90.0 : 0.0;
    st.clutch = 0.0;
    st.fuel = 38.4;
    st.fuel_per_lap = 2.15;
    st.fuel_laps = 17.8;
    st.tc = 3;
    st.abs = 2;
    st.brake_bias = 56.5;
    st.spotter_left = (std::fmod(t, 7.0) < 1.2) ? 1 : 0;
    st.spotter_right = (std::fmod(t + 3.5, 7.0) < 1.2) ? 1 : 0;
    st.tyre_fl = 82.0; st.tyre_fr = 84.0; st.tyre_rl = 77.0; st.tyre_rr = 79.0;
    st.tyre_press = {26.9, 27.2, 26.5, 26.6};
}

void parse_udp_hud(std::string_view json, osw::DashState& st) {
    auto num = [&](std::string_view k, double def) -> double {
        const std::string pat = "\"" + std::string(k) + "\":";
        const auto pos = json.find(pat);
        if (pos == std::string_view::npos) return def;
        std::size_t idx = pos + pat.size();
        while (idx < json.size() && (json[idx] == ' ' || json[idx] == '"')) ++idx;
        double v = def;
        if (auto [p, ec] = std::from_chars(json.data() + idx, json.data() + json.size(), v); ec == std::errc()) return v;
        return def;
    };
    st.rpm = static_cast<int>(num("rpm", st.rpm));
    st.max_rpm = std::max(1000, static_cast<int>(num("max_rpm", st.max_rpm)));
    st.speed = static_cast<int>(num("speed", st.speed));
    const int g = static_cast<int>(num("gear", 0));
    st.gear = (g < 0) ? "R" : (g == 0 ? "N" : std::to_string(g));
    st.delta_t = num("delta", st.delta_t);
    st.fuel = num("fuel", st.fuel);
    st.tc = static_cast<int>(num("tc", st.tc));
    st.abs = static_cast<int>(num("abs", st.abs));
    st.brake_bias = num("brake_bias", st.brake_bias);
    st.throttle = num("throttle", st.throttle);
    st.brake = num("brake", st.brake);
}

} // namespace

int main(int argc, char** argv) {
    const fs::path root_dir = resolve_root_dir(argc > 0 ? argv[0] : nullptr);
    const fs::path cfg_path = osw::paths::user_data_dir() / "config.ini";
    const fs::path lang_dir = root_dir / "lang";
    const fs::path ov_dir   = root_dir / "overlays";
    std::error_code ec;
    fs::create_directories(ov_dir, ec);

    osw::IniConfig cfg;
    (void)cfg.load(cfg_path.string());

    osw::I18nManager i18n;
    i18n.scan_directory(lang_dir);
    (void)i18n.set_language(cfg.get("SETTINGS", "language", "it"));

    HudProfile profile = HudProfile::make_default();
    const fs::path default_ov = ov_dir / "GT3_Race_HUD.ini";
    if (fs::exists(default_ov, ec)) {
        (void)profile.load(default_ov);
    } else {
        (void)profile.save(default_ov);
    }

    osw::UdpSocket udp_rx;
    (void)udp_rx.bind("0.0.0.0", 20778);
    udp_rx.set_non_blocking(true);
    std::array<uint8_t, 2048> rx_buf{};
    osw::DashState state{};

    bool locked_race_mode = false;
    bool sim_test = true;
    int dragging_idx = -1;
    ImVec2 drag_off{};
    std::string status_msg;
    std::array<float, 140> thr_hist{};
    std::array<float, 140> brk_hist{};
    std::size_t hist_head = 0;
    bool prev_f9 = false;
    double last_http_poll = 0.0;

    #ifndef _WIN32
    osw::theme::prepare_centered_glfw();
#endif
    if (!glfwInit()) return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
    glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
    glfwWindowHint(GLFW_FLOATING, GLFW_TRUE);

    int scr_w = 1280, scr_h = 720;
    if (GLFWmonitor* mon = glfwGetPrimaryMonitor()) {
        if (const GLFWvidmode* vm = glfwGetVideoMode(mon)) {
            scr_w = vm->width;
            scr_h = vm->height;
        }
    }

    #ifdef GLFW_X11_CLASS_NAME
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "opensimwheel-overlay-hud");
#endif
#ifdef GLFW_WAYLAND_APP_ID
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "opensimwheel-overlay-hud");
#endif
    GLFWwindow* win = glfwCreateWindow(scr_w, scr_h, "OpenSimWheel Overlay HUD", nullptr, nullptr);
    if (!win) { glfwTerminate(); return 1; }
    glfwSetWindowPos(win, 0, 0);
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    osw::theme::load_crisp_font(19.0f);
    osw::theme::apply_cockpit_3d();

    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();
        const bool cur_f9 = (glfwGetKey(win, GLFW_KEY_F9) == GLFW_PRESS);
        if (cur_f9 && !prev_f9) {
            locked_race_mode = !locked_race_mode;
#ifdef GLFW_MOUSE_PASSTHROUGH
            glfwSetWindowAttrib(win, GLFW_MOUSE_PASSTHROUGH, locked_race_mode ? GLFW_TRUE : GLFW_FALSE);
#endif
            if (locked_race_mode) sim_test = false;
        }
        prev_f9 = cur_f9;

        if (sim_test) {
            update_sim_hud(state, glfwGetTime());
        } else {
            int n = 0;
            while ((n = udp_rx.recv_from(rx_buf.data(), rx_buf.size())) > 0) {
                parse_udp_hud(std::string_view(reinterpret_cast<const char*>(rx_buf.data()), static_cast<std::size_t>(n)), state);
            }
            const double now_t = glfwGetTime();
            if ((now_t - last_http_poll) >= 0.05) {
                last_http_poll = now_t;
                const std::string body = osw::fetch_local_hub_telemetry(8080);
                if (!body.empty()) parse_udp_hud(body, state);
            }
        }

        thr_hist[hist_head] = std::clamp(static_cast<float>(state.throttle / 100.0), 0.0f, 1.0f);
        brk_hist[hist_head] = std::clamp(static_cast<float>(state.brake / 100.0), 0.0f, 1.0f);
        hist_head = (hist_head + 1) % thr_hist.size();
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        ImGui::SetNextWindowPos(ImVec2(14.0f, 14.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.88f);
        ImGui::Begin("##HudControlBar", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove);

        if (ImGui::Button(locked_race_mode ? "F9: Sblocca Overlay"
                                           : i18n.tr_cstr("ov_lock", "Blocca Overlay [Click-Through / F9]"))) {
            locked_race_mode = !locked_race_mode;
#ifdef GLFW_MOUSE_PASSTHROUGH
            glfwSetWindowAttrib(win, GLFW_MOUSE_PASSTHROUGH, locked_race_mode ? GLFW_TRUE : GLFW_FALSE);
#endif
            if (locked_race_mode) sim_test = false;
        }
        if (!locked_race_mode) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(130.0f);
            if (ImGui::BeginCombo("##HudLang", i18n.current_code().c_str())) {
                for (const auto& l : i18n.languages()) {
                    if (ImGui::Selectable(l.name.c_str(), l.code == i18n.current_code())) {
                        i18n.set_language(l.code);
                        cfg.set("SETTINGS", "language", l.code);
                        (void)cfg.save(cfg_path.string());
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            ImGui::Checkbox(i18n.tr_cstr("ov_sim_test", "Simula Dati"), &sim_test);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(110.0f);
            ImGui::SliderFloat(i18n.tr_cstr("ov_opacity", "Alpha"), &profile.bg_alpha, 0.15f, 1.0f, "%.2f");
            ImGui::SameLine();
            if (ImGui::Button(i18n.tr_cstr("ov_save_prof", "Salva Profilo"))) {
                if (profile.save(default_ov)) {
                    status_msg = i18n.tr("ov_saved_ok", "Profilo salvato!");
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("X")) {
                glfwSetWindowShouldClose(win, GLFW_TRUE);
            }

            for (std::size_t i = 0; i < profile.widgets.size(); ++i) {
                if (i > 0) ImGui::SameLine();
                ImGui::Checkbox(profile.widgets[i].title.c_str(), &profile.widgets[i].enabled);
            }
            if (!status_msg.empty()) {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0.3f, 0.95f, 0.5f, 1.0f), "%s", status_msg.c_str());
            }
        }
        ImGui::End();

        ImDrawList* dl = ImGui::GetBackgroundDrawList();
        const ImVec2 mp = ImGui::GetMousePos();
        const uint8_t alpha_u8 = static_cast<uint8_t>(std::clamp(profile.bg_alpha * 255.0f, 30.0f, 255.0f));

        if (!locked_race_mode && !ImGui::GetIO().WantCaptureMouse) {
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                dragging_idx = -1;
                for (int i = static_cast<int>(profile.widgets.size()) - 1; i >= 0; --i) {
                    const auto& w = profile.widgets[static_cast<std::size_t>(i)];
                    if (!w.enabled) continue;
                    if (mp.x >= w.x && mp.x <= w.x + w.w && mp.y >= w.y && mp.y <= w.y + w.h) {
                        dragging_idx = i;
                        drag_off = ImVec2(mp.x - w.x, mp.y - w.y);
                        break;
                    }
                }
            }
            if (dragging_idx >= 0 && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                auto& w = profile.widgets[static_cast<std::size_t>(dragging_idx)];
                w.x = std::clamp(std::round((mp.x - drag_off.x) / 4.0f) * 4.0f, 0.0f, static_cast<float>(scr_w) - w.w);
                w.y = std::clamp(std::round((mp.y - drag_off.y) / 4.0f) * 4.0f, 0.0f, static_cast<float>(scr_h) - w.h);
            }
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                dragging_idx = -1;
            }
        }

        char buf[128]{};
        ImFont* font = ImGui::GetFont();
        const float bsz = ImGui::GetFontSize();
        const float rpm_ratio = (state.max_rpm > 0)
            ? std::clamp(static_cast<float>(state.rpm) / static_cast<float>(state.max_rpm), 0.0f, 1.0f)
            : 0.0f;

        for (std::size_t i = 0; i < profile.widgets.size(); ++i) {
            const auto& w = profile.widgets[i];
            if (!w.enabled) continue;

            const ImVec2 p0(w.x, w.y);
            const ImVec2 p1(w.x + w.w, w.y + w.h);
            dl->AddRectFilled(p0, p1, IM_COL32(10, 15, 24, alpha_u8), 8.0f);
            dl->AddRect(p0, p1, locked_race_mode ? IM_COL32(0, 195, 235, 110) : IM_COL32(250, 204, 21, 220), 8.0f, 0, locked_race_mode ? 1.0f : 2.0f);

            switch (w.type) {
                case HudWidgetType::CompactGearRpm: {
                    const float bar_w = (w.w - 20.0f) * rpm_ratio;
                    const ImU32 rcol = (rpm_ratio > 0.93f) ? IM_COL32(239, 68, 68, 255) : IM_COL32(34, 225, 95, 255);
                    dl->AddRectFilled(ImVec2(p0.x + 10.0f, p0.y + 8.0f), ImVec2(p0.x + 10.0f + bar_w, p0.y + 20.0f), rcol, 3.0f);
                    dl->AddText(font, bsz * 2.1f, ImVec2(p0.x + 16.0f, p0.y + 28.0f), IM_COL32(255, 255, 255, 255), state.gear.c_str());
                    std::snprintf(buf, sizeof(buf), "%d km/h\n%d RPM", state.speed, state.rpm);
                    dl->AddText(font, bsz * 1.15f, ImVec2(p0.x + 95.0f, p0.y + 28.0f), IM_COL32(210, 235, 255, 255), buf);
                    break;
                }
                case HudWidgetType::DeltaAndLaps: {
                    const ImU32 dcol = (state.delta_t <= 0.0) ? IM_COL32(34, 225, 95, 255) : IM_COL32(239, 68, 68, 255);
                    std::snprintf(buf, sizeof(buf), "DELTA: %+.3fs", state.delta_t);
                    dl->AddText(font, bsz * 1.25f, ImVec2(p0.x + 12.0f, p0.y + 10.0f), dcol, buf);
                    std::snprintf(buf, sizeof(buf), "CUR %.2fs | BEST %.3fs", state.cur_lap, state.best_lap);
                    dl->AddText(font, bsz * 0.95f, ImVec2(p0.x + 12.0f, p0.y + 44.0f), IM_COL32(220, 230, 245, 255), buf);
                    break;
                }
                case HudWidgetType::SpotterRadar: {
                    dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), IM_COL32(140, 175, 210, 220), "SPOTTER");
                    if (state.spotter_left > 0) {
                        dl->AddRectFilled(ImVec2(p0.x + 8.0f, p0.y + 26.0f), ImVec2(p0.x + 42.0f, p1.y - 8.0f), IM_COL32(250, 140, 20, 245), 4.0f);
                    }
                    if (state.spotter_right > 0) {
                        dl->AddRectFilled(ImVec2(p1.x - 42.0f, p0.y + 26.0f), ImVec2(p1.x - 8.0f, p1.y - 8.0f), IM_COL32(250, 140, 20, 245), 4.0f);
                    }
                    break;
                }
                case HudWidgetType::PedalsAndSteer: {
                    dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), IM_COL32(140, 175, 210, 220), "INPUT TRACE");
                    const float gx0 = p0.x + 12.0f;
                    const float gy0 = p0.y + 28.0f;
                    const float gw = w.w - 24.0f;
                    const float gh = w.h - 38.0f;
                    dl->AddRectFilled(ImVec2(gx0, gy0), ImVec2(gx0 + gw, gy0 + gh), IM_COL32(14, 20, 30, 220), 4.0f);
                    const std::size_t N = thr_hist.size();
                    for (std::size_t k = 1; k < N; ++k) {
                        const std::size_t i0 = (hist_head + k - 1) % N;
                        const std::size_t i1 = (hist_head + k) % N;
                        const float x0 = gx0 + (static_cast<float>(k - 1) / static_cast<float>(N - 1)) * gw;
                        const float x1 = gx0 + (static_cast<float>(k) / static_cast<float>(N - 1)) * gw;
                        dl->AddLine(ImVec2(x0, gy0 + gh - thr_hist[i0] * gh), ImVec2(x1, gy0 + gh - thr_hist[i1] * gh), IM_COL32(34, 225, 95, 255), 2.0f);
                        dl->AddLine(ImVec2(x0, gy0 + gh - brk_hist[i0] * gh), ImVec2(x1, gy0 + gh - brk_hist[i1] * gh), IM_COL32(239, 68, 68, 255), 2.0f);
                    }
                    break;
                }
                case HudWidgetType::TyresAndBrakes: {
                    dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), IM_COL32(140, 175, 210, 220), "TYRES");
                    std::snprintf(buf, sizeof(buf), "FL %.0fC (%.1f)   FR %.0fC (%.1f)\nRL %.0fC (%.1f)   RR %.0fC (%.1f)",
                        state.tyre_fl, state.tyre_press[0], state.tyre_fr, state.tyre_press[1],
                        state.tyre_rl, state.tyre_press[2], state.tyre_rr, state.tyre_press[3]);
                    dl->AddText(font, bsz * 0.95f, ImVec2(p0.x + 12.0f, p0.y + 34.0f), IM_COL32(220, 250, 230, 255), buf);
                    break;
                }
                case HudWidgetType::FuelStrategy: {
                    dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), IM_COL32(140, 175, 210, 220), "FUEL");
                    std::snprintf(buf, sizeof(buf), "%.1f L (%.2f/lap)\nEst: %.1f laps", state.fuel, state.fuel_per_lap, state.fuel_laps);
                    dl->AddText(font, bsz * 0.98f, ImVec2(p0.x + 12.0f, p0.y + 30.0f), IM_COL32(240, 245, 255, 255), buf);
                    break;
                }
                case HudWidgetType::FlagsAndElec: {
                    dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), IM_COL32(140, 175, 210, 220), "ELECTRONICS");
                    std::snprintf(buf, sizeof(buf), "TC: %d  |  ABS: %d\nBB: %.1f%%", state.tc, state.abs, state.brake_bias);
                    dl->AddText(font, bsz * 0.98f, ImVec2(p0.x + 12.0f, p0.y + 30.0f), IM_COL32(255, 230, 170, 255), buf);
                    break;
                }
            }
        }

        ImGui::Render();
        int display_w = 0, display_h = 0;
        glfwGetFramebufferSize(win, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(win);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
