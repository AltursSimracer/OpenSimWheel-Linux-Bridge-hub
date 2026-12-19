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

#ifdef _WIN32
#ifndef popen
#define popen _popen
#endif
#ifndef pclose
#define pclose _pclose
#endif
#endif

#include "led_calibration_api.hpp"
#include <csignal>
#include "adapters/multi_port_udp_source.hpp"
#include "core/ini_config.hpp"
#include "core/kernel_guard.hpp"
#include "core/lap_and_profile.hpp"
#include "device/network/f1_udp_output.hpp"
#include "device/pxn/pxn_hid_device.hpp"
#include "device/wheels/multi_wheel_hid_device.hpp"
#include "ui/localization.hpp"
#include "ui/qr_generator.hpp"
#include "web/http_server.hpp"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace telemetry::adapters {
void set_pmr_max_rpm_tail_offset(int offset) noexcept;
int get_pmr_max_rpm_tail_offset() noexcept;
} // namespace telemetry::adapters

namespace {

struct SharedUiState {
    std::mutex mtx;
    telemetry::TelemetryFrame frame{};
    std::string active_sim{"Auto-Sniffer (14 Simulatori PC & Console)"};
    bool pxn_connected{false};
    std::string multi_wheel_name{"-"};
    bool demo_active{false};
    bool web_enabled{true};
    bool auto_profile_enabled{true};
    std::string active_profile_label{"GT3 / Endurance (540 deg)"};
    telemetry::core::LapTelemetryTracker lap_tracker{};
    telemetry::core::HubSettings settings{};
    int led_start_pct{40};
    int pmr_tail_offset{0};
    bool manual_led_lock{false};
};

struct FontSet {
    ImFont* regular{nullptr};
    ImFont* bold{nullptr};
    ImFont* xl{nullptr};
};

void open_url_in_browser(const std::string& url) {
#ifdef _WIN32
    std::string cmd = "start \"\" \"" + url + "\"";
#else
    std::string cmd = "gio open \"" + url + "\" >/dev/null 2>&1 || setsid -f xdg-open \"" + url + "\" >/dev/null 2>&1";
#endif
    (void)std::system(cmd.c_str());
}

std::filesystem::path get_led_calibration_path() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        return std::filesystem::path(xdg) / "opensimwheel" / "led_calibration.json";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return std::filesystem::path(home) / ".config" / "opensimwheel" / "led_calibration.json";
    }
    return "config/led_calibration.json";
}

void save_led_calibration_file(int start_pct, int shift_pct, int pmr_offset, bool locked) {
    PmrTelemetryMapper dummy_mapper;
    LedCalibrationApiController store(dummy_mapper, get_led_calibration_path());
    char payload[192];
    std::snprintf(
        payload, sizeof(payload),
        R"({"override_enabled":%s,"start_pct":%d,"shift_pct":%d,"tail_offset":%d})",
        locked ? "true" : "false",
        start_pct,
        shift_pct,
        pmr_offset
    );
    (void)store.handlePost(payload);
}

void load_led_calibration_file(SharedUiState& shared) {
    PmrTelemetryMapper dummy_mapper;
    LedCalibrationApiController store(dummy_mapper, get_led_calibration_path());
    const std::string json = store.handleGet();
    auto extract_int = [&](std::string_view key, int def) -> int {
        const auto pos = json.find(key);
        if (pos == std::string_view::npos) return def;
        const auto col = json.find(':', pos + key.size());
        if (col == std::string_view::npos) return def;
        return static_cast<int>(std::strtol(json.data() + col + 1, nullptr, 10));
    };
    std::lock_guard<std::mutex> lk(shared.mtx);
    shared.manual_led_lock = (json.find(R"("override_enabled":true)") != std::string::npos);
    shared.led_start_pct = std::clamp(extract_int("start_pct", 40), 20, 75);
    shared.settings.shift_led_pct = static_cast<uint8_t>(std::clamp(extract_int("shift_pct", 94), 80, 99));
    const int off = extract_int("tail_offset", 0);
    shared.pmr_tail_offset = (off == 40 || off == 44) ? off : 0;
}

void telemetry_worker(std::atomic<bool>& running, SharedUiState& shared) {
    telemetry::core::HubSettings cfg{};
    {
        std::lock_guard<std::mutex> lk(shared.mtx);
        cfg = shared.settings;
    }

    telemetry::web::HttpTelemetryServer http_server(cfg.http_port, "web");
    if (cfg.enable_http_server) {
        (void)http_server.start();
    }

    telemetry::device::pxn::PxnHidDevice pxn_wheel(cfg.shift_led_pct);
    telemetry::device::wheels::MultiWheelHidDevice multi_wheel;
    telemetry::device::network::F1UdpOutput f1_udp_out(cfg.target_ip, cfg.target_udp_port, 40);

    std::vector<uint16_t> ports{9001, 9003, 9005, 9007, 9009, 7576, 33739, 5300, 20778, 20777, 4444, 5606, 9011};
    if (cfg.listen_udp_port != 0) {
        ports.push_back(cfg.listen_udp_port);
    }
    telemetry::adapters::MultiPortUdpSource sniffer(ports);
    (void)sniffer.connect();

    const auto start_tp = std::chrono::steady_clock::now();

    while (running.load()) {
        bool demo = false;
        bool want_web = true;
        {
            std::lock_guard<std::mutex> lk(shared.mtx);
            demo = shared.demo_active;
            want_web = shared.web_enabled;
        }

        if (want_web && !http_server.is_running()) (void)http_server.start();
        if (!want_web && http_server.is_running()) http_server.stop();

        std::optional<telemetry::TelemetryFrame> frame;
        std::string sim_label = "Auto-Sniffer (9001..9009 / 7576)";

        if (demo) {
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_tp).count();
            const double wave = (std::sin(t * 1.8) + 1.0) * 0.5;
            telemetry::TelemetryFrame d{};
            d.max_rpm = 8500.0f;
            d.rpm = static_cast<float>(2400.0 + wave * 6100.0);
            d.speed_kmh = static_cast<float>(72.0 + wave * 238.0);
            d.gear = static_cast<int8_t>(1 + static_cast<int>(wave * 5.0));
            d.throttle = static_cast<float>(wave);
            d.ers_pct = static_cast<float>(35.0 + wave * 60.0);
            d.ers_active = (wave > 0.75);
            d.drs_active = (wave > 0.85);
            d.fuel_liters = 42.5f;
            frame = d;
            sim_label = "DEMO MODE (Test LED & LiveDash)";
        } else {
            frame = sniffer.poll();
            if (frame.has_value()) {
                sim_label = "LIVE  |  " + sniffer.active_source_name();
            }
        }
        static auto last_pxn_try = std::chrono::steady_clock::now() - std::chrono::seconds(5);
        if (cfg.enable_pxn_hid && !pxn_wheel.is_connected()) {
            const auto now_try = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now_try - last_pxn_try).count() >= 1500) {
                last_pxn_try = now_try;
                (void)pxn_wheel.open();
            }
        }
        static auto last_pxn_idle_ka = std::chrono::steady_clock::now();
        if (!frame.has_value() && cfg.enable_pxn_hid && pxn_wheel.is_connected()) {
            const auto now_ka = std::chrono::steady_clock::now();
            if (std::chrono::duration_cast<std::chrono::milliseconds>(now_ka - last_pxn_idle_ka).count() >= 500) {
                last_pxn_idle_ka = now_ka;
                telemetry::TelemetryFrame idle_f{};
                (void)pxn_wheel.send(idle_f);
            }
        }
        if (frame.has_value()) {
            last_pxn_idle_ka = std::chrono::steady_clock::now();
            {
                std::lock_guard<std::mutex> lk(shared.mtx);
                pxn_wheel.set_led_range(
                    static_cast<uint8_t>(std::clamp(shared.led_start_pct, 15, 75)),
                    shared.settings.shift_led_pct);
                telemetry::adapters::set_pmr_max_rpm_tail_offset(shared.pmr_tail_offset);
            }
            if (cfg.enable_pxn_hid) (void)pxn_wheel.send(*frame);
            if (cfg.enable_multi_wheel_hid && !pxn_wheel.is_connected()) (void)multi_wheel.send(*frame);
            if (cfg.enable_f1_udp) (void)f1_udp_out.send(*frame);
            if (http_server.is_running()) http_server.update_telemetry(*frame, sim_label);

            const double mono_now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_tp).count();
            std::lock_guard<std::mutex> lk(shared.mtx);
            shared.frame = *frame;
            shared.lap_tracker.update(*frame, mono_now);
            if (shared.auto_profile_enabled && !shared.manual_led_lock && sim_label != shared.active_sim && !demo) {
                const auto prof = telemetry::core::AutoProfileManager::resolve_for_source(sim_label, frame->max_rpm);
                shared.active_profile_label = prof.profile_name;
                shared.settings.shift_led_pct = prof.shift_led_pct;
                (void)telemetry::core::AutoProfileManager::apply_pxn_hardware_angle(prof.steering_angle_deg, 100);
            }
            shared.active_sim = sim_label;
        }

        {
            std::lock_guard<std::mutex> lk(shared.mtx);
            shared.pxn_connected = pxn_wheel.is_connected();
            shared.multi_wheel_name = multi_wheel.is_connected() ? std::string(multi_wheel.device_name()) : "-";
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    sniffer.disconnect();
    http_server.stop();
    pxn_wheel.close();
    multi_wheel.close();
    f1_udp_out.close();
}

void draw_racing_banner(std::string_view title, std::string_view subtitle, float rpm_ratio, ImFont* bold_font) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 68.0f;

    draw->AddRectFilledMultiColor(
        p0, ImVec2(p0.x + w, p0.y + h),
        IM_COL32(14, 32, 64, 255), IM_COL32(24, 68, 134, 255),
        IM_COL32(16, 46, 94, 255), IM_COL32(10, 22, 44, 255));
    draw->AddRectFilled(p0, ImVec2(p0.x + 6.0f, p0.y + h), IM_COL32(56, 189, 248, 255), 3.0f);
    draw->AddRect(p0, ImVec2(p0.x + w, p0.y + h), IM_COL32(56, 189, 248, 90), 8.0f);

    if (bold_font != nullptr) {
        draw->AddText(bold_font, 22.0f, ImVec2(p0.x + 20.0f, p0.y + 10.0f), IM_COL32(248, 250, 252, 255), title.data());
    } else {
        draw->AddText(ImVec2(p0.x + 20.0f, p0.y + 11.0f), IM_COL32(248, 250, 252, 255), title.data());
    }
    draw->AddText(ImVec2(p0.x + 20.0f, p0.y + 39.0f), IM_COL32(148, 218, 255, 255), subtitle.data());

    if (rpm_ratio > 0.001f) {
        const float bar_w = (w - 8.0f) * std::clamp(rpm_ratio, 0.0f, 1.0f);
        const ImU32 bar_col = (rpm_ratio > 0.90f) ? IM_COL32(244, 63, 94, 255) : IM_COL32(56, 189, 248, 255);
        draw->AddRectFilled(ImVec2(p0.x + 6.0f, p0.y + h - 5.0f), ImVec2(p0.x + 6.0f + bar_w, p0.y + h), bar_col);
    }

    ImGui::Dummy(ImVec2(w, h + 8.0f));
}

void draw_section_header(const char* label, const ImVec4& accent = ImVec4(0.22f, 0.74f, 0.97f, 1.0f)) {
    ImGui::TextColored(accent, "%s", label);
    ImGui::Separator();
    ImGui::Spacing();
}

void apply_modern_racing_style() {
    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 10.0f;
    st.ChildRounding = 10.0f;
    st.FrameRounding = 6.0f;
    st.PopupRounding = 8.0f;
    st.ScrollbarRounding = 8.0f;
    st.GrabRounding = 6.0f;
    st.WindowBorderSize = 0.0f;
    st.ChildBorderSize = 1.0f;
    st.FrameBorderSize = 1.0f;
    st.WindowPadding = ImVec2(16.0f, 14.0f);
    st.FramePadding = ImVec2(10.0f, 7.0f);
    st.ItemSpacing = ImVec2(10.0f, 8.0f);
    st.ScrollbarSize = 10.0f;

    ImVec4* c = st.Colors;
    c[ImGuiCol_Text]                 = ImVec4(0.95f, 0.96f, 0.98f, 1.00f);
    c[ImGuiCol_TextDisabled]         = ImVec4(0.55f, 0.62f, 0.72f, 1.00f);
    c[ImGuiCol_WindowBg]             = ImVec4(0.043f, 0.059f, 0.090f, 1.00f);
    c[ImGuiCol_ChildBg]              = ImVec4(0.067f, 0.094f, 0.153f, 1.00f);
    c[ImGuiCol_PopupBg]              = ImVec4(0.067f, 0.094f, 0.153f, 0.98f);
    c[ImGuiCol_Border]               = ImVec4(0.16f, 0.24f, 0.36f, 0.85f);
    c[ImGuiCol_FrameBg]              = ImVec4(0.105f, 0.149f, 0.231f, 1.00f);
    c[ImGuiCol_FrameBgHovered]       = ImVec4(0.145f, 0.208f, 0.322f, 1.00f);
    c[ImGuiCol_FrameBgActive]        = ImVec4(0.180f, 0.259f, 0.400f, 1.00f);
    c[ImGuiCol_TitleBg]              = ImVec4(0.055f, 0.082f, 0.133f, 1.00f);
    c[ImGuiCol_TitleBgActive]        = ImVec4(0.075f, 0.118f, 0.196f, 1.00f);
    c[ImGuiCol_CheckMark]            = ImVec4(0.22f, 0.74f, 0.97f, 1.00f);
    c[ImGuiCol_SliderGrab]           = ImVec4(0.22f, 0.74f, 0.97f, 1.00f);
    c[ImGuiCol_SliderGrabActive]     = ImVec4(0.38f, 0.82f, 0.99f, 1.00f);
    c[ImGuiCol_Button]               = ImVec4(0.13f, 0.38f, 0.72f, 1.00f);
    c[ImGuiCol_ButtonHovered]        = ImVec4(0.18f, 0.49f, 0.88f, 1.00f);
    c[ImGuiCol_ButtonActive]         = ImVec4(0.11f, 0.32f, 0.62f, 1.00f);
    c[ImGuiCol_Header]               = ImVec4(0.14f, 0.38f, 0.68f, 0.85f);
    c[ImGuiCol_HeaderHovered]        = ImVec4(0.18f, 0.48f, 0.84f, 0.95f);
    c[ImGuiCol_HeaderActive]         = ImVec4(0.22f, 0.54f, 0.92f, 1.00f);
    c[ImGuiCol_Separator]            = ImVec4(0.16f, 0.24f, 0.36f, 0.85f);
}
FontSet setup_crisp_fonts() {
    ImGuiIO& io = ImGui::GetIO();
    FontSet fs{};
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = true;

    constexpr std::array<const char*, 8> reg_paths{
        "/usr/share/fonts/google-noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "C:\\Windows\\Fonts\\segoeui.ttf"
    };
    constexpr std::array<const char*, 8> bold_paths{
        "/usr/share/fonts/google-noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/liberation-sans/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "C:\\Windows\\Fonts\\segoeuib.ttf"
    };

    for (const char* p : reg_paths) {
        std::error_code ec;
        if (std::filesystem::exists(p, ec)) {
            fs.regular = io.Fonts->AddFontFromFileTTF(p, 17.5f, &cfg);
            if (fs.regular != nullptr) break;
        }
    }
    for (const char* p : bold_paths) {
        std::error_code ec;
        if (std::filesystem::exists(p, ec)) {
            fs.bold = io.Fonts->AddFontFromFileTTF(p, 21.0f, &cfg);
            fs.xl = io.Fonts->AddFontFromFileTTF(p, 36.0f, &cfg);
            if (fs.bold != nullptr) break;
        }
    }
    if (fs.bold == nullptr) fs.bold = fs.regular;
    if (fs.xl == nullptr) fs.xl = fs.bold;
    return fs;
}

} // namespace

int main(int argc, char** argv) {
#ifndef _WIN32
    std::signal(SIGPIPE, SIG_IGN);
    std::signal(SIGHUP, SIG_IGN);
#endif
    bool console_mode = (argc > 0 && std::string_view(argv[0]).find("console") != std::string_view::npos);
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--console") console_mode = true;
    }
#ifdef GLFW_PLATFORM_X11
    glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
#endif
    if (!glfwInit()) return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#ifdef GLFW_X11_CLASS_NAME
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "opensimwheel-hub");
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, "opensimwheel-hub");
#endif
#ifdef GLFW_WAYLAND_APP_ID
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "opensimwheel-hub");
#endif

    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    int win_w = 960;
    int win_h = 840;
    int saved_x = -1, saved_y = -1;
    bool has_saved_geom = false;
    {
        const char* home = std::getenv("HOME");
        if (home && *home) {
            std::ifstream wf(std::filesystem::path(home) / ".config" / "opensimwheel" / "hub_win.cfg");
            int sw = 0, sh = 0, sx = -1, sy = -1;
            if (wf >> sw >> sh >> sx >> sy && sw >= 720 && sh >= 560) {
                win_w = sw; win_h = sh; saved_x = sx; saved_y = sy; has_saved_geom = true;
            }
        }
    }
    int mon_x = 0, mon_y = 0, mon_w = 0, mon_h = 0;
    if (GLFWmonitor* mon = glfwGetPrimaryMonitor()) {
        glfwGetMonitorWorkarea(mon, &mon_x, &mon_y, &mon_w, &mon_h);
        if (mon_w > 0 && mon_h > 0) {
            win_w = std::min(win_w, std::max(720, mon_w - 40));
            win_h = std::min(win_h, std::max(600, mon_h - 40));
        }
    }

    GLFWwindow* window = glfwCreateWindow(
        win_w, win_h,
        console_mode ? "OpenSimWheel Console Hub (PS4/PS5 & Xbox)" : "OpenSimWheel Linux Bridge Hub",
        nullptr, nullptr);
    if (window == nullptr) {
        glfwTerminate();
        return 1;
    }

    glfwSetWindowSizeLimits(window, 720, 560, GLFW_DONT_CARE, GLFW_DONT_CARE);
    if (has_saved_geom) {
        glfwSetWindowPos(window, saved_x, saved_y);
    } else if (mon_w > 0 && mon_h > 0) {
        glfwSetWindowPos(window, mon_x + (mon_w - win_w) / 2, mon_y + (mon_h - win_h) / 2);
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    const FontSet fonts = setup_crisp_fonts();
    apply_modern_racing_style();

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 130");

    const std::string config_path = "config.ini";
    telemetry::core::IniConfig ini;
    if (!ini.load(config_path)) {
        ini.apply_hub_settings(telemetry::core::HubSettings{});
        (void)ini.save(config_path);
    }

    SharedUiState shared;
    shared.settings = ini.to_hub_settings();
    load_led_calibration_file(shared);

    auto cur_lang = telemetry::ui::language_from_code(shared.settings.language);
    int lang_idx = static_cast<int>(cur_lang);
    constexpr auto lang_labels_sv = telemetry::ui::language_dropdown_labels();
    constexpr std::array<const char*, 5> lang_labels{
        lang_labels_sv[0].data(), lang_labels_sv[1].data(),
        lang_labels_sv[2].data(), lang_labels_sv[3].data(), lang_labels_sv[4].data()
    };

    constexpr std::array<const char*, 3> output_modes{"Auto (USB HID + Wi-Fi UDP)", "Solo USB HID (PXN / Wheel)", "Solo Wi-Fi UDP (F1 2020)"};
    int idx_out = 0;
    constexpr std::array<const char*, 7> sim_list{"Auto-Sniffer (Tutti / All)", "ACC (9001)", "AC (9003)", "LMU / rF2 (9005)", "ACE (9007)", "RRRE (9009)", "PMR (7576)"};
    int idx_sim = 0;

    bool show_shm_modal = false;
    bool shm_sel_acc = true, shm_sel_ac = true, shm_sel_ace = true, shm_sel_rrre = true;
    std::string shm_cfg_log;

    bool hub_active = false;
    bool show_qr_panel = true;
    bool hud_overlay_mode = false;
    std::string lap_export_msg;
    std::atomic<bool> worker_running{false};
    std::thread worker_thread;

    telemetry::core::KernelMemoryGuard kernel_guard;

    char buf_disp[64]{};
    std::snprintf(buf_disp, sizeof(buf_disp), "%s", shared.settings.target_ip.c_str());
    int vport_val = shared.settings.target_udp_port;
    int gport_val = shared.settings.listen_udp_port;
    int shift_pct_val = shared.settings.shift_led_pct;

    const std::string wired_ip = telemetry::ui::detect_wired_lan_ip();
    const std::string wifi_ip = telemetry::ui::detect_wifi_wlan_ip();
    const std::string best_ip = !wifi_ip.empty() ? wifi_ip : (!wired_ip.empty() ? wired_ip : telemetry::ui::detect_local_lan_ip());

    constexpr std::array<const char*, 7> dash_files{"livedash.html", "livedash_gt3.html", "livedash_hybrid.html", "livedash_classic.html", "livedash_f1_70s.html", "livedash_80s_race.html", "dash_studio.html"};
    constexpr std::array<const char*, 7> dash_chips{"Standard", "GT3", "Hybrid", "Classic", "70s F1", "80s Race", "Studio"};
    int selected_dash = 0;

    std::string cached_qr_url;
    telemetry::ui::QrMatrix qr_matrix;

    auto start_hub = [&]() {
        if (worker_running.load()) return;
#ifndef _WIN32
        (void)std::system("[ -f scripts/proton_shm_watcher.sh ] && setsid -f bash scripts/proton_shm_watcher.sh >/dev/null 2>&1");
#endif
        {
            std::lock_guard<std::mutex> lk(shared.mtx);
            shared.settings.target_ip = buf_disp;
            shared.settings.target_udp_port = static_cast<uint16_t>(std::clamp(vport_val, 1024, 65535));
            shared.settings.listen_udp_port = (gport_val >= 1024 && gport_val <= 65535) ? static_cast<uint16_t>(gport_val) : 0;
            shared.settings.shift_led_pct = static_cast<uint8_t>(std::clamp(shift_pct_val, 85, 99));
            shared.settings.language = std::string(telemetry::ui::get_ui_strings(cur_lang).lang_code);
            shared.settings.enable_pxn_hid = (idx_out != 2);
            shared.settings.enable_multi_wheel_hid = (idx_out != 2);
            shared.settings.enable_f1_udp = (idx_out != 1);
            ini.apply_hub_settings(shared.settings);
            (void)ini.save(config_path);
        }
        worker_running.store(true);
        worker_thread = std::thread(telemetry_worker, std::ref(worker_running), std::ref(shared));
        hub_active = true;
    };

    auto stop_hub = [&]() {
        if (worker_running.exchange(false)) {
            if (worker_thread.joinable()) worker_thread.join();
        }
        kernel_guard.restore_on_exit();
        hub_active = false;
    };

    bool auto_start_done = false;
    const bool auto_start_opt = ini.get_bool("UI", "auto_start_hub", false);

    while (!glfwWindowShouldClose(window)) {
        if (auto_start_opt && !auto_start_done) {
            auto_start_done = true;
            start_hub();
        }
        glfwPollEvents();
        if (!hud_overlay_mode) {
            static int lw = -1, lh = -1, lx = -99999, ly = -99999;
            int cw = 0, ch = 0, cx = 0, cy = 0;
            glfwGetWindowSize(window, &cw, &ch);
            glfwGetWindowPos(window, &cx, &cy);
            if (cw >= 720 && ch >= 560 && (cw != lw || ch != lh || cx != lx || cy != ly)) {
                lw = cw; lh = ch; lx = cx; ly = cy;
                if (const char* home = std::getenv("HOME"); home && *home) {
                    std::error_code ec;
                    auto dir = std::filesystem::path(home) / ".config" / "opensimwheel";
                    std::filesystem::create_directories(dir, ec);
                    std::ofstream wf(dir / "hub_win.cfg");
                    wf << cw << " " << ch << " " << cx << " " << cy << "\n";
                }
            }
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        const auto& txt = telemetry::ui::get_ui_strings(cur_lang);
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        if (!hub_active) {
            ImGui::Begin("##MainLauncher", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar);
            if (console_mode) {
                draw_racing_banner("OpenSimWheel Console Hub", "TELEMETRIA CONSOLE PS4/PS5 (GT7), XBOX (FORZA) & F1 UDP", 0.0f, fonts.bold);
                ImGui::TextWrapped("Collega PS4/PS5 o Xbox sulla stessa rete Wi-Fi/LAN. Per Gran Turismo 7 inserisci l'IP della PlayStation nel campo IP Console/Display.");
            } else {
                draw_racing_banner(txt.app_title, txt.app_subtitle, 0.0f, fonts.bold);
                ImGui::TextWrapped("%s", txt.notice_box.data());
            }
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // SEZIONE 1: Rete e Configurazione (senza riquadri BeginChild)
            draw_section_header("RETE, SIMULATORE & OUTPUT");

            const float label_col_w = std::clamp(ImGui::GetContentRegionAvail().x * 0.34f, 210.0f, 310.0f);
            if (ImGui::BeginTable("##FormGrid", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, label_col_w);
                ImGui::TableSetupColumn("Input", ImGuiTableColumnFlags_WidthStretch);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(ImVec4(0.30f, 0.90f, 0.48f, 1.0f), "%s", txt.lbl_lan_ip.data());
                ImGui::TableSetColumnIndex(1);
                if (!wired_ip.empty()) {
                    std::string u = "http://" + wired_ip + ":" + std::to_string(shared.settings.http_port) + "/";
                    ImGui::TextColored(ImVec4(0.30f, 0.90f, 0.48f, 1.0f), "%s", u.c_str());
                    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (ImGui::IsItemClicked()) open_url_in_browser(u);
                } else {
                    ImGui::TextDisabled("%s", txt.lbl_not_connected.data());
                }

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(ImVec4(0.35f, 0.80f, 1.00f, 1.0f), "%s", txt.lbl_wifi_ip.data());
                ImGui::TableSetColumnIndex(1);
                if (!wifi_ip.empty()) {
                    std::string u = "http://" + wifi_ip + ":" + std::to_string(shared.settings.http_port) + "/";
                    ImGui::TextColored(ImVec4(0.35f, 0.80f, 1.00f, 1.0f), "%s", u.c_str());
                    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (ImGui::IsItemClicked()) open_url_in_browser(u);
                } else {
                    ImGui::TextDisabled("%s", txt.lbl_not_connected.data());
                }

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::Text("%s", txt.lbl_disp_ip.data());
                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-1);
                ImGui::InputText("##disp", buf_disp, sizeof(buf_disp));

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::Text("%s", txt.lbl_disp_port.data());
                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-1);
                ImGui::InputInt("##vport", &vport_val);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::Text("%s", txt.lbl_game_port.data());
                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-1);
                ImGui::InputInt("##gport", &gport_val);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(ImVec4(0.98f, 0.76f, 0.25f, 1.0f), "LED Shift Point (%%)");
                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-1);
                ImGui::SliderInt("##shiftpct", &shift_pct_val, 85, 99, "%d%%");

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::Text("Output Mode");
                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-1);
                ImGui::Combo("##outmode", &idx_out, output_modes.data(), static_cast<int>(output_modes.size()));

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::Text("%s", txt.lbl_language.data());
                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-1);
                if (ImGui::Combo("##lang", &lang_idx, lang_labels.data(), static_cast<int>(lang_labels.size()))) {
                    cur_lang = static_cast<telemetry::ui::Language>(lang_idx);
                    shared.settings.language = std::string(telemetry::ui::get_ui_strings(cur_lang).lang_code);
                    ini.apply_hub_settings(shared.settings);
                    (void)ini.save(config_path);
                }

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::Text("Simulator");
                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-1);
                if (console_mode) {
                    constexpr std::array<const char*, 4> con_list{
                        "Auto-Sniffer Console (PS4/PS5 + Xbox + F1)",
                        "PlayStation 4 / 5 - Gran Turismo 7 (UDP 33739)",
                        "Xbox Series X|S / One - Forza Motorsport (UDP 5300)",
                        "PS4/PS5 & Xbox - F1 23/24/25 Console (UDP 20778)"
                    };
                    ImGui::Combo("##sim", &idx_sim, con_list.data(), static_cast<int>(con_list.size()));
                } else {
                    ImGui::Combo("##sim", &idx_sim, sim_list.data(), static_cast<int>(sim_list.size()));
                }

                ImGui::EndTable();
            }

            ImGui::Spacing();
            ImGui::Spacing();

            if (console_mode) {
                draw_section_header("SELEZIONE RAPIDA CONSOLE & DASH STUDIO", ImVec4(0.55f, 0.65f, 1.0f, 1.0f));
                const float cbtn_w = (ImGui::GetContentRegionAvail().x - 30.0f) * 0.25f;
                const char* c_names[4] = {"Auto-Sniffer", "PS4/PS5 GT7", "Xbox Forza", "F1 Console"};
                for (int ci = 0; ci < 4; ++ci) {
                    if (ci > 0) ImGui::SameLine();
                    const bool active_c = (idx_sim == ci);
                    ImGui::PushStyleColor(ImGuiCol_Button, active_c ? ImVec4(0.24f, 0.48f, 0.88f, 1.0f) : ImVec4(0.12f, 0.17f, 0.25f, 1.0f));
                    if (ImGui::Button(c_names[ci], ImVec2(cbtn_w, 32.0f))) idx_sim = ci;
                    ImGui::PopStyleColor();
                }
                ImGui::Spacing();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.08f, 0.46f, 0.54f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.12f, 0.58f, 0.68f, 1.0f));
                if (ImGui::Button("Dash Studio Console (Editor Widget Live)", ImVec2(-1, 34.0f))) {
                    if (!worker_running.load()) start_hub();
                    open_url_in_browser("http://127.0.0.1:" + std::to_string(shared.settings.http_port) + "/studio");
                }
                ImGui::PopStyleColor(2);
                ImGui::Spacing();
                bool auto_start_ui = ini.get_bool("UI", "auto_start_hub", false);
                if (ImGui::Checkbox("Avvio automatico telemetria Console all'apertura", &auto_start_ui)) {
                    ini.set_bool("UI", "auto_start_hub", auto_start_ui);
                    (void)ini.save(config_path);
                }
                const float footer_h = 54.0f;
                const float avail_y = ImGui::GetContentRegionAvail().y;
                if (avail_y > footer_h) ImGui::Dummy(ImVec2(0.0f, avail_y - footer_h));
            } else {
            // SEZIONE 2: Moduli e Strumenti Proton (senza riquadri BeginChild)
            draw_section_header("STRUMENTI & MODULI SUITE", ImVec4(0.35f, 0.85f, 0.65f, 1.0f));

            const char* shm_btn_lbl =
                (cur_lang == telemetry::ui::Language::EN) ? "Configure Simulators (/dev/shm Proton)" :
                (cur_lang == telemetry::ui::Language::DE) ? "Simulatoren (/dev/shm Proton)" :
                (cur_lang == telemetry::ui::Language::FR) ? "Simulateurs (/dev/shm Proton)" :
                (cur_lang == telemetry::ui::Language::ES) ? "Simuladores (/dev/shm Proton)" :
                                                           "Configura Simulatori (/dev/shm Proton)";
            if (ImGui::Button(shm_btn_lbl, ImVec2(-1, 34.0f))) {
                shm_cfg_log.clear();
                show_shm_modal = true;
            }

            const float mod_w = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.34f, 0.64f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.22f, 0.44f, 0.80f, 1.0f));
            if (ImGui::Button("FFB Control HUB (Direct Drive / PIDFF)", ImVec2(mod_w, 34.0f))) {
#ifndef _WIN32
                (void)std::system("setsid -f ./build/osw_ffb_gui >/dev/null 2>&1 || setsid -f osw_ffb_gui >/dev/null 2>&1");
#endif
            }
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.08f, 0.46f, 0.54f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.12f, 0.58f, 0.68f, 1.0f));
            if (ImGui::Button("Dash Studio (42 Widget Editor)", ImVec2(mod_w, 34.0f))) {
                if (!worker_running.load()) start_hub();
                open_url_in_browser("http://127.0.0.1:" + std::to_string(shared.settings.http_port) + "/studio");
            }
            ImGui::PopStyleColor(2);

            ImGui::Spacing();
            bool auto_start_ui = ini.get_bool("UI", "auto_start_hub", false);
            const char* auto_lbl =
                (cur_lang == telemetry::ui::Language::EN) ? "Auto-start telemetry & Proton bridges on launch" :
                (cur_lang == telemetry::ui::Language::DE) ? "Telemetrie & Proton-Bridges beim Start automatisch starten" :
                (cur_lang == telemetry::ui::Language::FR) ? "Demarrer automatiquement la telemetrie au lancement" :
                (cur_lang == telemetry::ui::Language::ES) ? "Iniciar telemetria automaticamente al abrir" :
                                                           "Avvio automatico telemetria e bridge Proton all'apertura";
            if (ImGui::Checkbox(auto_lbl, &auto_start_ui)) {
                ini.set_bool("UI", "auto_start_hub", auto_start_ui);
                (void)ini.save(config_path);
            }

            // Ancora il footer al fondo senza bisogno di BeginChild
            const float footer_h = 54.0f;
            const float avail_y = ImGui::GetContentRegionAvail().y;
            if (avail_y > footer_h) {
                ImGui::Dummy(ImVec2(0.0f, avail_y - footer_h));
            }
            } // fine else !console_mode

            if (show_shm_modal && !ImGui::IsPopupOpen("Steam Proton Bridge (/dev/shm)##ShmProtonCfgModal")) {
                ImGui::OpenPopup("Steam Proton Bridge (/dev/shm)##ShmProtonCfgModal");
            }
            ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(std::min(680.0f, vp->WorkSize.x * 0.92f), std::min(520.0f, vp->WorkSize.y * 0.90f)), ImGuiCond_Appearing);
            if (ImGui::BeginPopupModal("Steam Proton Bridge (/dev/shm)##ShmProtonCfgModal", &show_shm_modal, ImGuiWindowFlags_NoSavedSettings)) {
                ImGui::BeginChild("##ShmScrollBody", ImVec2(0, -46.0f), false);
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.10f, 0.14f, 0.22f, 0.95f));
                ImGui::BeginChild("##ShmHelpBox", ImVec2(-1, 145.0f), true);
                ImGui::TextWrapped("%s", txt.shm_popup_body.data());
                ImGui::EndChild();
                ImGui::PopStyleColor();

                ImGui::Spacing();
                draw_section_header("STEAM PROTON SHARED MEMORY (/dev/shm)", ImVec4(0.95f, 0.75f, 0.15f, 1.0f));
                ImGui::Checkbox("ACC  - Assetto Corsa Competizione (805550)", &shm_sel_acc);
                ImGui::Checkbox("AC   - Assetto Corsa (244210)", &shm_sel_ac);
                ImGui::Checkbox("ACE  - Assetto Corsa EVO (3058630)", &shm_sel_ace);
                ImGui::Checkbox("RRRE - RaceRoom Racing Experience (211500)", &shm_sel_rrre);

                ImGui::Spacing();
                draw_section_header(txt.kernel_section.data(), ImVec4(0.35f, 0.82f, 1.00f, 1.0f));
                const bool k_unlocked = telemetry::core::KernelMemoryGuard::is_memory_read_unlocked();
                ImGui::TextColored(k_unlocked ? ImVec4(0.30f, 0.92f, 0.50f, 1.0f) : ImVec4(0.98f, 0.76f, 0.25f, 1.0f),
                                   "%s", k_unlocked ? txt.kernel_status_unlocked.data() : txt.kernel_status_locked.data());
                if (!k_unlocked) {
                    if (ImGui::Button(txt.kernel_btn_unlock.data(), ImVec2(-1, 32.0f))) (void)kernel_guard.enable_for_session();
                } else if (kernel_guard.unlocked_by_this_session()) {
                    if (ImGui::Button(txt.kernel_btn_restore.data(), ImVec2(-1, 32.0f))) kernel_guard.restore_on_exit();
                }
                ImGui::TextDisabled("%s", txt.kernel_hint.data());

                if (!shm_cfg_log.empty()) {
                    ImGui::Spacing();
                    ImGui::BeginChild("##ShmModalLog", ImVec2(-1, 88.0f), true);
                    ImGui::TextWrapped("%s", shm_cfg_log.c_str());
                    ImGui::EndChild();
                }
                ImGui::EndChild();

                ImGui::Separator();
                const float bw = (ImGui::GetContentRegionAvail().x - 20.0f) / 3.0f;
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.11f, 0.58f, 0.30f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.15f, 0.70f, 0.38f, 1.0f));
                if (ImGui::Button("APPLICA / APPLY", ImVec2(bw, 34.0f))) {
                    shm_cfg_log.clear();
                    auto run_sc = [&](const char* rel, const char* tag) {
                        std::string fp = std::string("scripts/") + rel;
                        if (std::filesystem::exists(fp)) {
                            std::string cmd = "bash \"" + fp + "\" </dev/null 2>&1";
                            FILE* pipe = ::popen(cmd.c_str(), "r");
                            if (pipe) {
                                char buf[256];
                                while (std::fgets(buf, sizeof(buf), pipe)) shm_cfg_log += buf;
                                ::pclose(pipe);
                            }
                        } else {
                            shm_cfg_log += std::string("[SKIP] ") + tag + " (script non trovato)\n";
                        }
                    };
                    if (shm_sel_acc)  run_sc("setup_acc_proton.sh", "ACC");
                    if (shm_sel_ac)   run_sc("setup_ac_proton.sh", "AC");
                    if (shm_sel_ace)  run_sc("setup_ace_proton.sh", "ACE");
                    if (shm_sel_rrre) run_sc("setup_rrre_proton.sh", "RRRE");
                    if (shm_cfg_log.empty()) shm_cfg_log = "[OK] Bridge /dev/shm attivato!";
                }
                ImGui::PopStyleColor(2);

                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.72f, 0.42f, 0.08f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.85f, 0.50f, 0.12f, 1.0f));
                if (ImGui::Button("DISABILITA /dev/shm", ImVec2(bw, 34.0f))) {
                    shm_cfg_log.clear();
                    std::error_code ec;
                    int removed = 0;
                    const char* shm_names[] = {
                        "/dev/shm/acpmf_physics", "/dev/shm/acpmf_graphics", "/dev/shm/acpmf_static",
                        "/dev/shm/IRSDKMemMapFileName", "/dev/shm/R3E"
                    };
                    for (const char* p : shm_names) {
                        if (std::filesystem::exists(p, ec) && std::filesystem::remove(p, ec)) ++removed;
                    }
                    shm_cfg_log = "[OK] Modalita lettura /dev/shm chiusa (" + std::to_string(removed) + " buffer rimossi).";
                }
                ImGui::PopStyleColor(2);

                ImGui::SameLine();
                if (ImGui::Button("CHIUDI / CLOSE", ImVec2(bw, 34.0f))) {
                    show_shm_modal = false;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }

            ImGui::Separator();
            const float avail_footer = ImGui::GetContentRegionAvail().x;
            const float exit_btn_w = 150.0f;
            const float start_btn_w = std::max(200.0f, avail_footer - exit_btn_w - 10.0f);

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.60f, 0.30f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.15f, 0.74f, 0.38f, 1.0f));
            if (ImGui::Button(txt.btn_start.data(), ImVec2(start_btn_w, 42.0f))) start_hub();
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.64f, 0.18f, 0.20f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.80f, 0.24f, 0.26f, 1.0f));
            if (ImGui::Button(txt.btn_exit.data(), ImVec2(exit_btn_w, 42.0f))) glfwSetWindowShouldClose(window, GLFW_TRUE);
            ImGui::PopStyleColor(2);

            ImGui::End();
        } else {
            telemetry::TelemetryFrame frame{};
            std::string sim_name, prof_label;
            bool pxn_ok = false, demo_on = false, web_on = true, auto_prof = true;
            double live_delta = 0.0, best_lap = 0.0;
            int lap_count = 0;
            {
                std::lock_guard<std::mutex> lk(shared.mtx);
                frame = shared.frame;
                sim_name = shared.active_sim;
                prof_label = shared.active_profile_label;
                pxn_ok = shared.pxn_connected;
                demo_on = shared.demo_active;
                web_on = shared.web_enabled;
                auto_prof = shared.auto_profile_enabled;
                live_delta = shared.lap_tracker.live_delta_sec();
                best_lap = shared.lap_tracker.best_lap_time_sec();
                lap_count = static_cast<int>(shared.lap_tracker.history().size());
            }

            const float rpm_ratio = (frame.max_rpm > 0.0f) ? (frame.rpm / frame.max_rpm) : 0.0f;

            if (hud_overlay_mode) {
                ImGui::Begin("##OverlayHudBar", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar);
                ImDrawList* odl = ImGui::GetWindowDrawList();
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const float w = ImGui::GetContentRegionAvail().x;
                const int lit = static_cast<int>(std::round(std::clamp(rpm_ratio, 0.0f, 1.0f) * 15.0f));
                const float sp = (w - 20.0f) / 15.0f;
                for (int i = 0; i < 15; ++i) {
                    ImU32 c = IM_COL32(35, 42, 54, 255);
                    if (i < lit) c = (i < 5 || i >= 10) ? IM_COL32(35, 140, 255, 255) : IM_COL32(250, 45, 45, 255);
                    odl->AddCircleFilled(ImVec2(p0.x + 14.0f + i * sp, p0.y + 9.0f), 7.5f, c);
                }
                ImGui::Dummy(ImVec2(w, 20.0f));

                char gbuf[8]{};
                if (frame.gear < 0) std::snprintf(gbuf, sizeof(gbuf), "R");
                else if (frame.gear == 0) std::snprintf(gbuf, sizeof(gbuf), "N");
                else std::snprintf(gbuf, sizeof(gbuf), "%d", frame.gear);

                if (ImGui::BeginTable("##HudDataTable", 5, ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("G", ImGuiTableColumnFlags_WidthFixed, 90.0f);
                    ImGui::TableSetupColumn("SPD", ImGuiTableColumnFlags_WidthFixed, 145.0f);
                    ImGui::TableSetupColumn("RPM", ImGuiTableColumnFlags_WidthFixed, 155.0f);
                    ImGui::TableSetupColumn("DLT", ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("BTN", ImGuiTableColumnFlags_WidthFixed, 175.0f);

                    ImGui::TableNextRow();
                    if (fonts.bold != nullptr) ImGui::PushFont(fonts.bold);
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextColored(ImVec4(0.22f, 0.80f, 1.00f, 1.0f), "G: %s", gbuf);
                    ImGui::TableSetColumnIndex(1);
                    ImGui::Text("%.0f km/h", static_cast<double>(frame.speed_kmh));
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.25f, 1.0f), "%.0f RPM", static_cast<double>(frame.rpm));
                    ImGui::TableSetColumnIndex(3);
                    ImVec4 dcol = (live_delta <= 0.0) ? ImVec4(0.30f, 0.94f, 0.50f, 1.0f) : ImVec4(0.96f, 0.32f, 0.32f, 1.0f);
                    ImGui::TextColored(dcol, "DELTA: %+.2fs", live_delta);
                    if (fonts.bold != nullptr) ImGui::PopFont();

                    ImGui::TableSetColumnIndex(4);
                    if (ImGui::Button("ESPANDI HUB", ImVec2(-1, 28.0f))) {
                        hud_overlay_mode = false;
                        glfwSetWindowAttrib(window, GLFW_FLOATING, GLFW_FALSE);
                        glfwSetWindowSize(window, win_w, win_h);
                    }
                    ImGui::EndTable();
                }
                ImGui::End();

                ImGui::Render();
                int dw = 0, dh = 0;
                glfwGetFramebufferSize(window, &dw, &dh);
                glViewport(0, 0, dw, dh);
                glClearColor(0.04f, 0.06f, 0.09f, 0.92f);
                glClear(GL_COLOR_BUFFER_BIT);
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                glfwSwapBuffers(window);
                continue;
            }

            ImGui::Begin("##StatusDash", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar);
            draw_racing_banner(txt.status_active_title, sim_name, rpm_ratio, fonts.bold);


            if (ImGui::BeginTable("##LiveMetrics", 3, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_BordersInnerV)) {
                auto centered_cell = [&](const char* lbl, const char* val, ImVec4 col) {
                    ImGui::TableNextColumn();
                    const float cw = ImGui::GetColumnWidth();
                    const float lw = ImGui::CalcTextSize(lbl).x;
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (cw - lw) * 0.5f));
                    ImGui::TextDisabled("%s", lbl);
                    if (fonts.xl != nullptr) ImGui::PushFont(fonts.xl);
                    const float vw = ImGui::CalcTextSize(val).x;
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (cw - vw) * 0.5f));
                    ImGui::TextColored(col, "%s", val);
                    if (fonts.xl != nullptr) ImGui::PopFont();
                };

                char gear_buf[8]{};
                if (frame.gear < 0) std::snprintf(gear_buf, sizeof(gear_buf), "R");
                else if (frame.gear == 0) std::snprintf(gear_buf, sizeof(gear_buf), "N");
                else std::snprintf(gear_buf, sizeof(gear_buf), "%d", frame.gear);

                char rpm_buf[24]{}, spd_buf[24]{};
                std::snprintf(rpm_buf, sizeof(rpm_buf), "%.0f", static_cast<double>(frame.rpm));
                std::snprintf(spd_buf, sizeof(spd_buf), "%.0f km/h", static_cast<double>(frame.speed_kmh));

                centered_cell("GEAR", gear_buf, ImVec4(0.22f, 0.78f, 1.00f, 1.0f));
                centered_cell("RPM", rpm_buf, ImVec4(0.96f, 0.97f, 0.99f, 1.0f));
                centered_cell("SPEED", spd_buf, ImVec4(0.30f, 0.88f, 0.48f, 1.0f));
                ImGui::EndTable();
            }
            ImGui::Spacing();
            const float ers_frac = std::clamp(frame.ers_pct / 100.0f, 0.0f, 1.0f);
            const ImVec4 ers_col = frame.ers_active ? ImVec4(0.95f, 0.45f, 0.08f, 1.0f) : ImVec4(0.22f, 0.74f, 0.97f, 1.0f);
            char ers_txt[64]{};
            std::snprintf(ers_txt, sizeof(ers_txt), "ERS / BAT: %.1f%%  [%s]", static_cast<double>(frame.ers_pct), frame.ers_active ? "DEPLOY" : "READY");
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ers_col);
            ImGui::ProgressBar(ers_frac, ImVec2(-1, 22.0f), ers_txt);
            ImGui::PopStyleColor();

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            ImVec4 delta_col = (live_delta <= 0.0) ? ImVec4(0.30f, 0.92f, 0.50f, 1.0f) : ImVec4(0.95f, 0.35f, 0.35f, 1.0f);
            ImGui::TextColored(delta_col, "Delta Live: %+.2fs", live_delta);
            ImGui::SameLine();
            ImGui::Text("  |  Best: %.2fs (%d giri)  |  Profilo: %s", best_lap, lap_count, prof_label.c_str());

            ImGui::Spacing();
            if (ImGui::SmallButton("ESPORTA GIRI CSV")) {
                std::lock_guard<std::mutex> lk(shared.mtx);
                lap_export_msg = shared.lap_tracker.export_csv("session_laps.csv") ? "[OK] Salvato session_laps.csv" : "[ERR] Errore CSV";
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(auto_prof ? "Auto-Angolo Sterzo: ON" : "Auto-Angolo Sterzo: OFF")) {
                std::lock_guard<std::mutex> lk(shared.mtx);
                shared.auto_profile_enabled = !shared.auto_profile_enabled;
            }
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.48f, 0.78f, 1.0f));
            if (ImGui::SmallButton("OVERLAY HUD (ALWAYS-ON-TOP)")) {
                hud_overlay_mode = true;
                glfwSetWindowAttrib(window, GLFW_FLOATING, GLFW_TRUE);
                glfwSetWindowSize(window, 780, 74);
                glfwSetWindowPos(window, 140, 12);
            }
            ImGui::PopStyleColor();
            if (!lap_export_msg.empty()) {
                ImGui::SameLine();
                ImGui::TextColored(ImVec4(0.30f, 0.90f, 0.48f, 1.0f), "%s", lap_export_msg.c_str());
            }
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            const char* active_dash_file = (console_mode && selected_dash == 0) ? "livedash_console_gt3.html" : dash_files[static_cast<std::size_t>(selected_dash)];
            const std::string full_net_url = "http://" + best_ip + ":" + std::to_string(shared.settings.http_port) + "/" + active_dash_file;


            ImGui::TextColored(ImVec4(0.22f, 0.74f, 0.97f, 1.0f), "LIVE DASH (iPad / Phone / 2nd Monitor)");
            const float demo_btn_w = 185.0f;
            ImGui::SameLine(std::max(320.0f, ImGui::GetWindowWidth() - demo_btn_w - 16.0f));
            if (ImGui::SmallButton(demo_on ? txt.btn_demo_off.data() : txt.btn_demo_on.data())) {
                std::lock_guard<std::mutex> lk(shared.mtx);
                shared.demo_active = !shared.demo_active;
            }

            ImGui::Spacing();
            if (web_on) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.06f, 0.65f, 0.43f, 1.0f));
                if (ImGui::Button("DASH: ATTIVA (ON)", ImVec2(185.0f, 28.0f))) {
                    std::lock_guard<std::mutex> lk(shared.mtx);
                    shared.web_enabled = false;
                }
                ImGui::PopStyleColor();
            } else {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.18f, 0.18f, 1.0f));
                if (ImGui::Button("DASH: SPENTA (OFF)", ImVec2(185.0f, 28.0f))) {
                    std::lock_guard<std::mutex> lk(shared.mtx);
                    shared.web_enabled = true;
                }
                ImGui::PopStyleColor();
            }
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.30f, 0.88f, 0.48f, 1.0f), "%s", full_net_url.c_str());
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsItemClicked()) open_url_in_browser(full_net_url);

            ImGui::Spacing();
            const float chip_w = (ImGui::GetContentRegionAvail().x - 6.0f * 6.0f) / 7.0f;
            for (int i = 0; i < 7; ++i) {
                if (i > 0) ImGui::SameLine(0.0f, 6.0f);
                const bool is_sel = (selected_dash == i);
                ImGui::PushStyleColor(ImGuiCol_Button, is_sel ? ImVec4(0.14f, 0.52f, 0.85f, 1.0f) : ImVec4(0.12f, 0.17f, 0.25f, 1.0f));
                if (ImGui::Button(dash_chips[static_cast<std::size_t>(i)], ImVec2(chip_w, 28.0f))) selected_dash = i;
                ImGui::PopStyleColor();
            }

            if (show_qr_panel) {
                ImGui::Spacing();
                if (full_net_url != cached_qr_url) {
                    cached_qr_url = full_net_url;
                    qr_matrix = telemetry::ui::QrMatrix::encode(full_net_url);
                }
                const int qsz = qr_matrix.size();
                if (qsz > 0) {
                    ImDrawList* qdraw = ImGui::GetWindowDrawList();
                    const float cell = 5.0f;
                    const float pad = 8.0f;
                    const ImVec2 qp = ImGui::GetCursorScreenPos();
                    const float bsz = qsz * cell + pad * 2.0f;
                    qdraw->AddRectFilled(qp, ImVec2(qp.x + bsz, qp.y + bsz), IM_COL32(255, 255, 255, 255), 6.0f);
                    for (int y = 0; y < qsz; ++y) {
                        for (int x = 0; x < qsz; ++x) {
                            if (qr_matrix.module_at(x, y)) {
                                qdraw->AddRectFilled(
                                    ImVec2(qp.x + pad + x * cell, qp.y + pad + y * cell),
                                    ImVec2(qp.x + pad + (x + 1) * cell, qp.y + pad + (y + 1) * cell),
                                    IM_COL32(15, 18, 22, 255));
                            }
                        }
                    }
                    ImGui::Dummy(ImVec2(bsz + 14.0f, bsz));
                    ImGui::SameLine();
                    ImGui::BeginGroup();
                    ImGui::TextColored(pxn_ok ? ImVec4(0.30f, 0.90f, 0.48f, 1.0f) : ImVec4(0.75f, 0.80f, 0.88f, 1.0f),
                                       "%s", pxn_ok ? txt.status_wheel_ok.data() : txt.status_wheel_wait.data());
                    ImGui::Spacing();
                    ImGui::TextWrapped("%s", txt.qr_hint.data());
                    ImGui::Spacing();
                    if (ImGui::Button("APRI SU MONITOR", ImVec2(190.0f, 30.0f))) open_url_in_browser(full_net_url);
                    ImGui::EndGroup();
                }
            }
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            {
                int ui_start = 40, ui_shift = 94, ui_pmr_off = 0;
                bool ui_lock = false;
                float cur_rpm = 0.0f, cur_max = 8500.0f;
                {
                    std::lock_guard<std::mutex> lk(shared.mtx);
                    ui_start = shared.led_start_pct;
                    ui_shift = static_cast<int>(shared.settings.shift_led_pct);
                    ui_pmr_off = shared.pmr_tail_offset;
                    ui_lock = shared.manual_led_lock;
                    cur_rpm = shared.frame.rpm;
                    cur_max = std::max(1000.0f, shared.frame.max_rpm);
                }

                ImGui::TextColored(ImVec4(0.45f, 0.78f, 1.0f, 1.0f), "CALIBRAZIONE BARRA 15 LED RPM");
                ImGui::SameLine(std::max(300.0f, ImGui::GetWindowWidth() - 185.0f));
                if (ImGui::Checkbox("Blocca manuale", &ui_lock)) {
                    {
                        std::lock_guard<std::mutex> lk(shared.mtx);
                        shared.manual_led_lock = ui_lock;
                    }
                    save_led_calibration_file(ui_start, ui_shift, ui_pmr_off, ui_lock);
                }

                ImGui::Spacing();
                const float ratio = cur_rpm / cur_max;
                const float s_norm = static_cast<float>(ui_start) / 100.0f;
                const float e_norm = std::max(s_norm + 0.05f, (static_cast<float>(ui_shift) / 100.0f) - 0.03f);
                const float fill = std::clamp((ratio - s_norm) / (e_norm - s_norm), 0.0f, 1.0f);
                const int lit = static_cast<int>(std::round(fill * 15.0f));
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const ImVec2 p0 = ImGui::GetCursorScreenPos();
                const float avail_w = ImGui::GetContentRegionAvail().x;
                const float led_w = (avail_w - 14.0f * 4.0f) / 15.0f;
                for (int i = 0; i < 15; ++i) {
                    const ImU32 col = (i < lit)
                        ? (i < 5 ? IM_COL32(0, 210, 40, 255) : (i < 10 ? IM_COL32(255, 165, 0, 255) : IM_COL32(255, 35, 35, 255)))
                        : IM_COL32(35, 42, 54, 255);
                    dl->AddRectFilled(
                        ImVec2(p0.x + i * (led_w + 4.0f), p0.y),
                        ImVec2(p0.x + i * (led_w + 4.0f) + led_w, p0.y + 9.0f),
                        col, 3.0f);
                }
                ImGui::Dummy(ImVec2(avail_w, 14.0f));

                bool changed = false;
                const float half_w = std::max(120.0f, (avail_w - 16.0f) * 0.5f);
                ImGui::PushItemWidth(half_w);
                if (ImGui::SliderInt("##ledstart", &ui_start, 20, 75, "Inizio: %d%%")) { changed = true; ui_lock = true; }
                ImGui::SameLine(0.0f, 16.0f);
                if (ImGui::SliderInt("##ledshift", &ui_shift, 80, 99, "Shift: %d%%")) { changed = true; ui_lock = true; }
                ImGui::PopItemWidth();

                ImGui::Spacing();
                ImGui::AlignTextToFramePadding();
                ImGui::Text("PMR Fondo Scala:");
                ImGui::SameLine();
                const int offsets[3] = {0, 44, 40};
                const char* labels[3] = {"Auto", "n-44 (GT3/Road)", "n-40 (Proto)"};
                for (int k = 0; k < 3; ++k) {
                    if (k > 0) ImGui::SameLine();
                    const bool active = (ui_pmr_off == offsets[k]);
                    ImGui::PushStyleColor(ImGuiCol_Button, active ? ImVec4(0.15f, 0.55f, 0.30f, 1.0f) : ImVec4(0.12f, 0.17f, 0.25f, 1.0f));
                    if (ImGui::Button(labels[k])) { ui_pmr_off = offsets[k]; changed = true; }
                    ImGui::PopStyleColor();
                }

                if (changed) {
                    if (ui_shift <= ui_start + 5) ui_shift = std::min(99, ui_start + 5);
                    {
                        std::lock_guard<std::mutex> lk(shared.mtx);
                        shared.led_start_pct = ui_start;
                        shared.settings.shift_led_pct = static_cast<uint8_t>(ui_shift);
                        shared.pmr_tail_offset = ui_pmr_off;
                        shared.manual_led_lock = ui_lock;
                    }
                    save_led_calibration_file(ui_start, ui_shift, ui_pmr_off, ui_lock);
                }
            }
            const float dash_footer_h = 54.0f;
            const float avail_y2 = ImGui::GetContentRegionAvail().y;
            if (avail_y2 > dash_footer_h) ImGui::Dummy(ImVec2(0.0f, avail_y2 - dash_footer_h));

            ImGui::Separator();
            const float exit_w = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.42f, 0.08f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.88f, 0.50f, 0.12f, 1.0f));
            if (ImGui::Button(txt.btn_stop_hub.data(), ImVec2(exit_w, 42.0f))) stop_hub();
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.68f, 0.16f, 0.16f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.85f, 0.22f, 0.22f, 1.0f));
            if (ImGui::Button("CHIUDI PROGRAMMA", ImVec2(exit_w, 42.0f))) {
                stop_hub();
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            ImGui::PopStyleColor(2);

            ImGui::End();
        }

        ImGui::Render();
        int dw = 0, dh = 0;
        glfwGetFramebufferSize(window, &dw, &dh);
        glViewport(0, 0, dw, dh);
        glClearColor(0.043f, 0.059f, 0.090f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    stop_hub();
#ifndef _WIN32
    (void)std::system("pkill -TERM -x osw_ffb_gui 2>/dev/null || true");
    (void)std::system("pkill -f 'proton_shm_watcher.sh|rf2_mem_reader.py|lmu_shm_sender.py|acc_shm_sender.py|ace_shm_sender.py|ac_shm_sender.py|r3e_shm_sender.py' 2>/dev/null || true");
#endif
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    if (!hud_overlay_mode) {
        int fw = 0, fh = 0, fx = 0, fy = 0;
        glfwGetWindowSize(window, &fw, &fh);
        glfwGetWindowPos(window, &fx, &fy);
        const char* home = std::getenv("HOME");
        if (home && *home && fw >= 720 && fh >= 560) {
            std::error_code ec;
            auto dir = std::filesystem::path(home) / ".config" / "opensimwheel";
            std::filesystem::create_directories(dir, ec);
            std::ofstream wf(dir / "hub_win.cfg");
            wf << fw << " " << fh << " " << fx << " " << fy << "\n";
        }
    }
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
