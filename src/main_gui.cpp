#include "adapters/multi_port_udp_source.hpp"
#include "core/ini_config.hpp"
#include "core/kernel_guard.hpp"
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
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

struct SharedUiState {
    std::mutex mtx;
    telemetry::TelemetryFrame frame{};
    std::string active_sim{"..."};
    bool pxn_connected{false};
    std::string multi_wheel_name{"-"};
    bool demo_active{false};
    bool config_dirty{false};
    telemetry::core::HubSettings settings{};
};

void telemetry_worker(std::atomic<bool>& running, SharedUiState& shared) {
    telemetry::core::HubSettings current_cfg{};
    {
        std::lock_guard<std::mutex> lk(shared.mtx);
        current_cfg = shared.settings;
    }

    telemetry::web::HttpTelemetryServer http_server(current_cfg.http_port, "web");
    if (current_cfg.enable_http_server) {
        (void)http_server.start();
    }

    telemetry::device::pxn::PxnHidDevice pxn_wheel(current_cfg.shift_led_pct);
    telemetry::device::wheels::MultiWheelHidDevice multi_wheel;
    telemetry::device::network::F1UdpOutput f1_udp_out(current_cfg.target_ip, current_cfg.target_udp_port, 40);

    std::vector<uint16_t> ports{9001, 9003, 9005, 9007, 9009, 7576};
    if (current_cfg.listen_udp_port != 0) {
        ports.push_back(current_cfg.listen_udp_port);
    }
    telemetry::adapters::MultiPortUdpSource sniffer(ports);
    (void)sniffer.connect();

    const auto start_tp = std::chrono::steady_clock::now();

    while (running.load()) {
        bool demo = false;
        bool dirty = false;
        telemetry::core::HubSettings new_cfg{};
        {
            std::lock_guard<std::mutex> lk(shared.mtx);
            demo = shared.demo_active;
            if (shared.config_dirty) {
                dirty = true;
                new_cfg = shared.settings;
                shared.config_dirty = false;
            }
        }

        if (dirty) {
            current_cfg = new_cfg;
            pxn_wheel.set_shift_threshold(current_cfg.shift_led_pct);
            f1_udp_out.set_target(current_cfg.target_ip, current_cfg.target_udp_port);
            if (!current_cfg.enable_pxn_hid) pxn_wheel.close();
            if (!current_cfg.enable_multi_wheel_hid) multi_wheel.close();
            if (!current_cfg.enable_f1_udp) f1_udp_out.close();
        }

        std::optional<telemetry::TelemetryFrame> frame;
        std::string sim_label = "Standby (UDP 9001..9009 / 7576)";

        if (demo) {
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_tp).count();
            const double wave = (std::sin(t * 1.8) + 1.0) * 0.5;
            telemetry::TelemetryFrame d{};
            d.max_rpm = 8500.0f;
            d.rpm = static_cast<float>(2200.0 + wave * 6300.0);
            d.speed_kmh = static_cast<float>(65.0 + wave * 240.0);
            d.gear = static_cast<int8_t>(1 + static_cast<int>(wave * 5.0));
            d.throttle = static_cast<float>(wave);
            d.brake = static_cast<float>(wave < 0.2 ? (0.2 - wave) * 4.0 : 0.0);
            d.drs_active = (wave > 0.85);
            d.fuel_liters = 42.5f;
            frame = d;
            sim_label = "DEMO MODE (Live Simulation)";
        } else {
            frame = sniffer.poll();
            if (frame.has_value()) {
                sim_label = "LIVE  |  UDP Port " + std::to_string(sniffer.active_port());
            }
        }

        if (frame.has_value()) {
            if (current_cfg.enable_pxn_hid) (void)pxn_wheel.send(*frame);
            if (current_cfg.enable_multi_wheel_hid && !pxn_wheel.is_connected()) (void)multi_wheel.send(*frame);
            if (current_cfg.enable_f1_udp) (void)f1_udp_out.send(*frame);
            if (current_cfg.enable_http_server) http_server.update_telemetry(*frame, sim_label);

            std::lock_guard<std::mutex> lk(shared.mtx);
            shared.frame = *frame;
            shared.active_sim = sim_label;
        }

        {
            std::lock_guard<std::mutex> lk(shared.mtx);
            shared.pxn_connected = pxn_wheel.is_connected();
            shared.multi_wheel_name = multi_wheel.is_connected()
                ? std::string(multi_wheel.device_name())
                : "-";
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    sniffer.disconnect();
    http_server.stop();
    pxn_wheel.close();
    multi_wheel.close();
    f1_udp_out.close();
}

void apply_motorsport_theme() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 10.0f;
    s.ChildRounding = 10.0f;
    s.FrameRounding = 7.0f;
    s.PopupRounding = 8.0f;
    s.GrabRounding = 6.0f;
    s.WindowPadding = ImVec2(20.0f, 18.0f);
    s.FramePadding = ImVec2(14.0f, 9.0f);
    s.ItemSpacing = ImVec2(14.0f, 11.0f);
    s.ChildBorderSize = 1.5f;
    s.FrameBorderSize = 1.0f;

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = ImVec4(0.05f, 0.07f, 0.11f, 1.00f);
    c[ImGuiCol_ChildBg]          = ImVec4(0.09f, 0.13f, 0.19f, 1.00f);
    c[ImGuiCol_PopupBg]          = ImVec4(0.08f, 0.11f, 0.17f, 0.99f);
    c[ImGuiCol_Border]           = ImVec4(0.24f, 0.36f, 0.54f, 0.80f);
    c[ImGuiCol_Text]             = ImVec4(0.97f, 0.98f, 1.00f, 1.00f);
    c[ImGuiCol_TextDisabled]     = ImVec4(0.72f, 0.79f, 0.88f, 1.00f);
    c[ImGuiCol_FrameBg]          = ImVec4(0.14f, 0.20f, 0.30f, 1.00f);
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.19f, 0.27f, 0.40f, 1.00f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.24f, 0.35f, 0.50f, 1.00f);
    c[ImGuiCol_Button]           = ImVec4(0.16f, 0.45f, 0.82f, 1.00f);
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.24f, 0.56f, 0.96f, 1.00f);
    c[ImGuiCol_ButtonActive]     = ImVec4(0.13f, 0.36f, 0.68f, 1.00f);
    c[ImGuiCol_Header]           = ImVec4(0.18f, 0.44f, 0.80f, 0.85f);
    c[ImGuiCol_HeaderHovered]    = ImVec4(0.24f, 0.55f, 0.95f, 0.95f);
    c[ImGuiCol_SliderGrab]       = ImVec4(0.25f, 0.78f, 1.00f, 1.00f);
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.45f, 0.88f, 1.00f, 1.00f);
    c[ImGuiCol_CheckMark]        = ImVec4(0.25f, 0.92f, 0.55f, 1.00f);
}

void draw_racing_banner(std::string_view title, std::string_view subtitle, ImFont* big_font) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 72.0f;

    draw->AddRectFilledMultiColor(
        p0, ImVec2(p0.x + w, p0.y + h),
        IM_COL32(16, 42, 84, 255), IM_COL32(30, 84, 164, 255),
        IM_COL32(20, 58, 118, 255), IM_COL32(12, 28, 56, 255));
    draw->AddRectFilled(p0, ImVec2(p0.x + 8.0f, p0.y + h), IM_COL32(56, 189, 248, 255));
    draw->AddRect(p0, ImVec2(p0.x + w, p0.y + h), IM_COL32(56, 189, 248, 110), 6.0f);

    if (big_font != nullptr) {
        draw->AddText(big_font, 25.0f, ImVec2(p0.x + 22.0f, p0.y + 10.0f), IM_COL32(255, 255, 255, 255), title.data());
    } else {
        draw->AddText(ImVec2(p0.x + 22.0f, p0.y + 12.0f), IM_COL32(255, 255, 255, 255), title.data());
    }
    draw->AddText(ImVec2(p0.x + 22.0f, p0.y + 42.0f), IM_COL32(165, 228, 255, 255), subtitle.data());
    ImGui::Dummy(ImVec2(w, h + 8.0f));
}

struct FontSet {
    ImFont* regular{nullptr};
    ImFont* large{nullptr};
    ImFont* telemetry_xl{nullptr};
};

FontSet setup_crisp_fonts() {
    ImGuiIO& io = ImGui::GetIO();
    FontSet fs{};
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = true;

    constexpr std::array<const char*, 6> bold_paths{
        "/usr/share/fonts/liberation-sans/LiberationSans-Bold.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "C:\\Windows\\Fonts\\segoeuib.ttf"
    };
    constexpr std::array<const char*, 6> reg_paths{
        "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "C:\\Windows\\Fonts\\segoeui.ttf"
    };

    for (const char* path : reg_paths) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            fs.regular = io.Fonts->AddFontFromFileTTF(path, 19.0f, &cfg);
            if (fs.regular != nullptr) break;
        }
    }
    for (const char* path : bold_paths) {
        std::error_code ec;
        if (std::filesystem::exists(path, ec)) {
            fs.large = io.Fonts->AddFontFromFileTTF(path, 24.0f, &cfg);
            fs.telemetry_xl = io.Fonts->AddFontFromFileTTF(path, 46.0f, &cfg);
            if (fs.large != nullptr) break;
        }
    }
    if (fs.large == nullptr) fs.large = fs.regular;
    if (fs.telemetry_xl == nullptr) fs.telemetry_xl = fs.large;
    return fs;
}

} // namespace

int main() {
    if (!glfwInit()) {
        return 1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);

    constexpr int win_w = 1060;
    constexpr int win_h = 730;
    GLFWwindow* window = glfwCreateWindow(win_w, win_h, "OpenSimWheel Linux Bridge Hub", nullptr, nullptr);
    if (window == nullptr) {
        glfwTerminate();
        return 1;
    }

    if (GLFWmonitor* mon = glfwGetPrimaryMonitor()) {
        int mx = 0, my = 0, mw = 0, mh = 0;
        glfwGetMonitorWorkarea(mon, &mx, &my, &mw, &mh);
        if (mw > 0 && mh > 0) {
            glfwSetWindowPos(window, mx + (mw - win_w) / 2, my + (mh - win_h) / 2);
        }
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    const FontSet fonts = setup_crisp_fonts();
    apply_motorsport_theme();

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

    auto cur_lang = telemetry::ui::language_from_code(shared.settings.language);
    int lang_idx = static_cast<int>(cur_lang);
    constexpr auto lang_labels_sv = telemetry::ui::language_dropdown_labels();
    constexpr std::array<const char*, 5> lang_labels{
        lang_labels_sv[0].data(), lang_labels_sv[1].data(),
        lang_labels_sv[2].data(), lang_labels_sv[3].data(), lang_labels_sv[4].data()
    };

    bool show_shm_popup = !ini.get_bool("UI", "hide_shm_notice", false);
    bool shm_dont_show = false;

    bool hub_active_screen = false;
    std::atomic<bool> worker_running{false};
    std::thread worker_thread;

    telemetry::core::KernelMemoryGuard kernel_guard;

    char buf_disp[64]{};
    std::snprintf(buf_disp, sizeof(buf_disp), "%s", shared.settings.target_ip.c_str());
    int vport_val = shared.settings.target_udp_port;
    int gport_val = shared.settings.listen_udp_port;
    int shift_pct_val = shared.settings.shift_led_pct;

    const std::string lan_ip = telemetry::ui::detect_local_lan_ip();
    constexpr std::array<const char*, 6> dash_routes{"/", "/gt3", "/hybrid", "/studio", "/laps", "/timing"};
    constexpr std::array<const char*, 6> dash_labels{"LiveDash Standard", "GT3 Dash", "Hybrid / F1", "Dash Studio (42 Widget)", "Lap Analyzer", "PitWall Timing"};
    int selected_route = 0;

    std::string cached_qr_url;
    telemetry::ui::QrMatrix qr_matrix;

    auto start_hub = [&]() {
        if (worker_running.load()) return;
        {
            std::lock_guard<std::mutex> lk(shared.mtx);
            shared.settings.target_ip = buf_disp;
            shared.settings.target_udp_port = static_cast<uint16_t>(std::clamp(vport_val, 1024, 65535));
            shared.settings.listen_udp_port = (gport_val >= 1024 && gport_val <= 65535) ? static_cast<uint16_t>(gport_val) : 0;
            shared.settings.shift_led_pct = static_cast<uint8_t>(std::clamp(shift_pct_val, 85, 99));
            shared.settings.language = std::string(telemetry::ui::get_ui_strings(cur_lang).lang_code);
            ini.apply_hub_settings(shared.settings);
            (void)ini.save(config_path);
        }
        worker_running.store(true);
        worker_thread = std::thread(telemetry_worker, std::ref(worker_running), std::ref(shared));
        hub_active_screen = true;
    };

    auto stop_hub = [&]() {
        if (worker_running.exchange(false)) {
            if (worker_thread.joinable()) {
                worker_thread.join();
            }
        }
        kernel_guard.restore_on_exit();
        hub_active_screen = false;
    };

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        const auto& txt = telemetry::ui::get_ui_strings(cur_lang);
        const ImGuiViewport* vp = ImGui::GetMainViewport();

        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGuiWindowFlags main_flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove;
        if (show_shm_popup) {
            main_flags |= ImGuiWindowFlags_NoInputs;
        }

        if (!hub_active_screen) {
            ImGui::Begin("##MainLauncher", nullptr, main_flags);
            draw_racing_banner(txt.app_title, txt.app_subtitle, fonts.large);

            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ImVec4(0.80f, 0.88f, 1.00f, 1.0f), "%s:", txt.lbl_language.data());
            ImGui::SameLine();
            ImGui::SetNextItemWidth(210.0f);
            if (ImGui::Combo("##LangCombo", &lang_idx, lang_labels.data(), static_cast<int>(lang_labels.size()))) {
                cur_lang = static_cast<telemetry::ui::Language>(lang_idx);
                shared.settings.language = std::string(telemetry::ui::get_ui_strings(cur_lang).lang_code);
                ini.apply_hub_settings(shared.settings);
                (void)ini.save(config_path);
            }
            ImGui::SameLine(vp->WorkSize.x - 310.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.14f, 0.38f, 0.62f, 1.0f));
            if (ImGui::Button(txt.btn_shm_help.data(), ImVec2(290.0f, 38.0f))) {
                show_shm_popup = true;
            }
            ImGui::PopStyleColor();

            ImGui::Spacing();

            ImGui::BeginChild("##CardNetwork", ImVec2(-1, 320.0f), true);
            ImGui::TextWrapped("%s", txt.notice_box.data());
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::BeginTable("##FormGrid", 2, ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthFixed, 325.0f);
                ImGui::TableSetupColumn("Input", ImGuiTableColumnFlags_WidthStretch);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.55f, 1.0f), "%s", txt.lbl_lan_ip.data());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.55f, 1.0f), "http://%s:%d/", lan_ip.c_str(), shared.settings.http_port);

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
                ImGui::TextColored(ImVec4(1.00f, 0.80f, 0.30f, 1.0f), "%s", txt.lbl_shift_pct.data());
                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-1);
                ImGui::SliderInt("##shift", &shift_pct_val, 85, 99);

                ImGui::EndTable();
            }
            ImGui::EndChild();

            ImGui::Spacing();

            ImGui::BeginChild("##CardKernel", ImVec2(-1, 134.0f), true);
            ImGui::TextColored(ImVec4(0.38f, 0.82f, 1.00f, 1.0f), "%s", txt.kernel_section.data());
            ImGui::Spacing();
            const bool k_unlocked = telemetry::core::KernelMemoryGuard::is_memory_read_unlocked();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(k_unlocked ? ImVec4(0.35f, 0.95f, 0.55f, 1.0f) : ImVec4(1.00f, 0.80f, 0.30f, 1.0f),
                               "%s", k_unlocked ? txt.kernel_status_unlocked.data() : txt.kernel_status_locked.data());
            if (!k_unlocked) {
                ImGui::SameLine(ImGui::GetWindowWidth() - 375.0f);
                if (ImGui::Button(txt.kernel_btn_unlock.data(), ImVec2(355.0f, 36.0f))) {
                    (void)kernel_guard.enable_for_session();
                }
            } else if (kernel_guard.unlocked_by_this_session()) {
                ImGui::SameLine(ImGui::GetWindowWidth() - 375.0f);
                if (ImGui::Button(txt.kernel_btn_restore.data(), ImVec2(355.0f, 36.0f))) {
                    kernel_guard.restore_on_exit();
                }
            }
            ImGui::TextWrapped("%s", txt.kernel_hint.data());
            ImGui::EndChild();

            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.11f, 0.64f, 0.31f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.16f, 0.78f, 0.39f, 1.0f));
            if (ImGui::Button(txt.btn_start.data(), ImVec2(vp->WorkSize.x - 205.0f, 50.0f))) {
                start_hub();
            }
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.66f, 0.18f, 0.18f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.84f, 0.24f, 0.24f, 1.0f));
            if (ImGui::Button(txt.btn_exit.data(), ImVec2(165.0f, 50.0f))) {
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
            ImGui::PopStyleColor(2);

            ImGui::End();
        } else {
            telemetry::TelemetryFrame frame{};
            std::string sim_name;
            bool pxn_ok = false;
            bool demo_on = false;
            {
                std::lock_guard<std::mutex> lk(shared.mtx);
                frame = shared.frame;
                sim_name = shared.active_sim;
                pxn_ok = shared.pxn_connected;
                demo_on = shared.demo_active;
            }

            ImGui::Begin("##StatusDash", nullptr, main_flags);
            draw_racing_banner(txt.status_active_title, sim_name, fonts.large);

            ImGui::SetNextItemWidth(205.0f);
            if (ImGui::Combo("##LangActive", &lang_idx, lang_labels.data(), static_cast<int>(lang_labels.size()))) {
                cur_lang = static_cast<telemetry::ui::Language>(lang_idx);
            }
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, demo_on ? ImVec4(0.82f, 0.46f, 0.10f, 1.0f) : ImVec4(0.16f, 0.46f, 0.82f, 1.0f));
            if (ImGui::Button(demo_on ? txt.btn_demo_off.data() : txt.btn_demo_on.data(), ImVec2(250.0f, 38.0f))) {
                std::lock_guard<std::mutex> lk(shared.mtx);
                shared.demo_active = !shared.demo_active;
            }
            ImGui::PopStyleColor();
            ImGui::SameLine(vp->WorkSize.x - 310.0f);
            if (ImGui::Button(txt.btn_shm_help.data(), ImVec2(290.0f, 38.0f))) {
                show_shm_popup = true;
            }

            ImGui::Spacing();

            ImGui::BeginChild("##LedStripBox", ImVec2(-1, 62.0f), true);
            ImDrawList* draw = ImGui::GetWindowDrawList();
            const ImVec2 led_origin = ImGui::GetCursorScreenPos();
            const float led_spacing = (ImGui::GetContentRegionAvail().x - 24.0f) / 15.0f;
            const double pct = (frame.max_rpm > 0.0f) ? std::clamp(frame.rpm / frame.max_rpm, 0.0f, 1.0f) : 0.0f;
            const int lit_leds = static_cast<int>(std::round(pct * 15.0));

            for (int i = 0; i < 15; ++i) {
                const ImVec2 center(led_origin.x + 18.0f + i * led_spacing, led_origin.y + 21.0f);
                ImU32 col = IM_COL32(42, 49, 62, 255);
                if (i < lit_leds) {
                    col = (i < 5 || i >= 10) ? IM_COL32(35, 135, 255, 255) : IM_COL32(252, 48, 48, 255);
                    draw->AddCircleFilled(center, 17.0f, (col & 0x00FFFFFFU) | 0x55000000U);
                }
                draw->AddCircleFilled(center, 12.0f, col);
            }
            ImGui::EndChild();
            ImGui::Spacing();

            const float col_w = (vp->WorkSize.x - 52.0f) * 0.52f;
            ImGui::BeginChild("##LeftCard", ImVec2(col_w, -1), true);
            ImGui::TextColored(pxn_ok ? ImVec4(0.35f, 0.95f, 0.55f, 1.0f) : ImVec4(0.80f, 0.85f, 0.94f, 1.0f),
                               "%s", pxn_ok ? txt.status_wheel_ok.data() : txt.status_wheel_wait.data());
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            char gear_buf[8]{};
            if (frame.gear < 0) std::snprintf(gear_buf, sizeof(gear_buf), "R");
            else if (frame.gear == 0) std::snprintf(gear_buf, sizeof(gear_buf), "N");
            else std::snprintf(gear_buf, sizeof(gear_buf), "%d", frame.gear);

            if (fonts.telemetry_xl != nullptr) ImGui::PushFont(fonts.telemetry_xl);
            ImGui::TextColored(ImVec4(0.38f, 0.85f, 1.00f, 1.00f), "G: %s", gear_buf);
            ImGui::SameLine(160.0f);
            ImGui::Text("%.0f km/h", static_cast<double>(frame.speed_kmh));
            if (fonts.telemetry_xl != nullptr) ImGui::PopFont();

            ImGui::TextColored(ImVec4(1.00f, 0.80f, 0.30f, 1.00f), "RPM: %.0f / %.0f",
                               static_cast<double>(frame.rpm), static_cast<double>(frame.max_rpm));
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.22f, 0.88f, 0.45f, 1.0f));
            ImGui::ProgressBar(std::clamp(frame.throttle, 0.0f, 1.0f), ImVec2(-1, 20.0f), "THROTTLE");
            ImGui::PopStyleColor();
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImVec4(0.95f, 0.25f, 0.25f, 1.0f));
            ImGui::ProgressBar(std::clamp(frame.brake, 0.0f, 1.0f), ImVec2(-1, 20.0f), "BRAKE");
            ImGui::PopStyleColor();

            ImGui::Spacing();
            ImGui::Text("Fuel: %.1f L   |   TC: %d   |   ABS: %d   |   DRS: %s",
                        static_cast<double>(frame.fuel_liters), frame.tc, frame.abs,
                        frame.drs_active ? "ACTIVE" : "OFF");

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            const bool k_unlocked = telemetry::core::KernelMemoryGuard::is_memory_read_unlocked();
            ImGui::TextColored(k_unlocked ? ImVec4(0.35f, 0.95f, 0.55f, 1.0f) : ImVec4(1.00f, 0.80f, 0.30f, 1.0f),
                               "%s", k_unlocked ? txt.kernel_status_unlocked.data() : txt.kernel_status_locked.data());
            if (!k_unlocked) {
                if (ImGui::Button(txt.kernel_btn_unlock.data(), ImVec2(-1, 36.0f))) {
                    (void)kernel_guard.enable_for_session();
                }
            }

            ImGui::Spacing();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.18f, 0.18f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.90f, 0.24f, 0.24f, 1.0f));
            if (ImGui::Button(txt.btn_stop_hub.data(), ImVec2(-1, 48.0f))) {
                stop_hub();
            }
            ImGui::PopStyleColor(2);
            ImGui::EndChild();

            ImGui::SameLine();

            ImGui::BeginChild("##RightCard", ImVec2(-1, -1), true);
            ImGui::TextColored(ImVec4(0.38f, 0.82f, 1.00f, 1.00f), "%s", txt.qr_title.data());
            ImGui::Spacing();
            ImGui::SetNextItemWidth(-1);
            ImGui::Combo("##DashRoute", &selected_route, dash_labels.data(), static_cast<int>(dash_labels.size()));

            const std::string full_url = "http://" + lan_ip + ":" +
                std::to_string(shared.settings.http_port) + dash_routes[static_cast<std::size_t>(selected_route)];
            ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.55f, 1.0f), "%s", full_url.c_str());
            ImGui::Spacing();

            if (full_url != cached_qr_url) {
                cached_qr_url = full_url;
                qr_matrix = telemetry::ui::QrMatrix::encode(full_url);
            }

            const int qsz = qr_matrix.size();
            if (qsz > 0) {
                ImDrawList* rdraw = ImGui::GetWindowDrawList();
                const float cell = 6.6f;
                const float pad = 12.0f;
                const ImVec2 qr_pos = ImGui::GetCursorScreenPos();
                const float box_size = qsz * cell + pad * 2.0f;
                rdraw->AddRectFilled(qr_pos, ImVec2(qr_pos.x + box_size, qr_pos.y + box_size), IM_COL32(255, 255, 255, 255), 8.0f);
                for (int y = 0; y < qsz; ++y) {
                    for (int x = 0; x < qsz; ++x) {
                        if (qr_matrix.module_at(x, y)) {
                            rdraw->AddRectFilled(
                                ImVec2(qr_pos.x + pad + x * cell, qr_pos.y + pad + y * cell),
                                ImVec2(qr_pos.x + pad + (x + 1) * cell, qr_pos.y + pad + (y + 1) * cell),
                                IM_COL32(12, 16, 22, 255));
                        }
                    }
                }
                ImGui::Dummy(ImVec2(box_size, box_size + 10.0f));
            }
            ImGui::TextWrapped("%s", txt.qr_hint.data());
            ImGui::EndChild();

            ImGui::End();
        }
        if (show_shm_popup) {
            ImGui::GetForegroundDrawList()->AddRectFilled(
                vp->WorkPos, ImVec2(vp->WorkPos.x + vp->WorkSize.x, vp->WorkPos.y + vp->WorkSize.y),
                IM_COL32(0, 0, 0, 175));

            ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + 44.0f, vp->WorkPos.y + 60.0f), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x - 88.0f, 360.0f), ImGuiCond_Always);
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.07f, 0.11f, 0.18f, 0.99f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.28f, 0.80f, 1.00f, 1.00f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.5f);
            ImGui::SetNextWindowFocus();

            ImGui::Begin("##ShmNoticeOverlay", nullptr,
                         ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                         ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

            if (fonts.large != nullptr) ImGui::PushFont(fonts.large);
            ImGui::TextColored(ImVec4(0.32f, 0.84f, 1.00f, 1.0f), "%s", txt.shm_popup_title.data());
            if (fonts.large != nullptr) ImGui::PopFont();

            ImGui::SameLine(ImGui::GetWindowWidth() - 48.0f);
            if (ImGui::Button("X", ImVec2(32.0f, 30.0f))) {
                show_shm_popup = false;
            }
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::TextWrapped("%s", txt.shm_popup_body.data());

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::Checkbox(txt.shm_popup_dont_show.data(), &shm_dont_show);
            ImGui::SameLine(ImGui::GetWindowWidth() - 155.0f);
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.62f, 0.32f, 1.0f));
            if (ImGui::Button("OK", ImVec2(135.0f, 36.0f))) {
                if (shm_dont_show) {
                    ini.set_bool("UI", "hide_shm_notice", true);
                    (void)ini.save(config_path);
                }
                show_shm_popup = false;
            }
            ImGui::PopStyleColor();

            ImGui::End();
            ImGui::PopStyleVar();
            ImGui::PopStyleColor(2);
        }

        ImGui::Render();
        int dw = 0, dh = 0;
        glfwGetFramebufferSize(window, &dw, &dh);
        glViewport(0, 0, dw, dh);
        glClearColor(0.05f, 0.07f, 0.11f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
    }

    stop_hub();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
