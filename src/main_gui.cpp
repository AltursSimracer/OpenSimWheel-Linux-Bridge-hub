#include "adapters/multi_port_udp_source.hpp"
#include "core/composite_output.hpp"
#include "core/ini_config.hpp"
#include "device/network/f1_udp_output.hpp"
#include "device/pxn/pxn_hid_device.hpp"
#include "device/wheels/multi_wheel_hid_device.hpp"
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
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

struct SharedUiState {
    std::mutex mtx;
    telemetry::TelemetryFrame frame{};
    std::string active_sim{"In attesa del simulatore..."};
    bool pxn_connected{false};
    std::string multi_wheel_name{"Nessuno"};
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
        std::string sim_label = "In attesa del simulatore...";

        if (demo) {
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_tp).count();
            const double wave = (std::sin(t * 1.8) + 1.0) * 0.5;
            telemetry::TelemetryFrame d{};
            d.max_rpm = 8500.0f;
            d.rpm = static_cast<float>(2200.0 + wave * 6300.0);
            d.speed_kmh = static_cast<float>(60.0 + wave * 235.0);
            d.gear = static_cast<int8_t>(1 + static_cast<int>(wave * 5.0));
            d.throttle = static_cast<float>(wave);
            d.drs_active = (wave > 0.85);
            d.fuel_liters = 42.5f;
            frame = d;
            sim_label = "DEMO MODE (Test LED & Web)";
        } else {
            frame = sniffer.poll();
            if (frame.has_value()) {
                sim_label = "Connesso (Porta UDP " + std::to_string(sniffer.active_port()) + ")";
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
                : "Nessuno";
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    sniffer.disconnect();
    http_server.stop();
    pxn_wheel.close();
    multi_wheel.close();
    f1_udp_out.close();
}

} // namespace

int main() {
    if (!glfwInit()) {
        return 1;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(980, 620, "OpenSimWheel Pit-Wall Hub v0.1.0 (C++20)", nullptr, nullptr);
    if (window == nullptr) {
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.0f;
    style.FrameRounding = 5.0f;
    style.GrabRounding = 4.0f;
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.08f, 0.09f, 0.11f, 1.00f);
    style.Colors[ImGuiCol_Header] = ImVec4(0.16f, 0.28f, 0.48f, 0.80f);
    style.Colors[ImGuiCol_Button] = ImVec4(0.15f, 0.35f, 0.65f, 1.00f);
    style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.20f, 0.45f, 0.80f, 1.00f);

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    const std::string config_path = "config.ini";
    telemetry::core::IniConfig ini;
    if (!ini.load(config_path)) {
        ini.apply_hub_settings(telemetry::core::HubSettings{});
        (void)ini.save(config_path);
    }

    SharedUiState shared;
    shared.settings = ini.to_hub_settings();

    char ip_buf[64]{};
    std::snprintf(ip_buf, sizeof(ip_buf), "%s", shared.settings.target_ip.c_str());
    int udp_port_val = shared.settings.target_udp_port;
    int shift_pct_val = shared.settings.shift_led_pct;

    const std::string lan_ip = telemetry::ui::detect_local_lan_ip();
    constexpr std::array<const char*, 6> dash_routes{"/", "/gt3", "/hybrid", "/studio", "/laps", "/timing"};
    constexpr std::array<const char*, 6> dash_labels{"LiveDash Standard", "GT3 Dash", "Hybrid / F1", "Dash Studio (42 Widget)", "Lap Analyzer", "PitWall Timing"};
    int selected_route = 0;

    std::string cached_qr_url;
    telemetry::ui::QrMatrix qr_matrix;

    std::atomic<bool> running{true};
    std::thread worker(telemetry_worker, std::ref(running), std::ref(shared));

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        telemetry::TelemetryFrame frame{};
        std::string sim_name;
        bool pxn_ok = false;
        std::string other_wheel;
        bool demo_on = false;
        {
            std::lock_guard<std::mutex> lk(shared.mtx);
            frame = shared.frame;
            sim_name = shared.active_sim;
            pxn_ok = shared.pxn_connected;
            other_wheel = shared.multi_wheel_name;
            demo_on = shared.demo_active;
        }

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("PitWallMain", nullptr,
                     ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

        ImGui::TextColored(ImVec4(0.30f, 0.70f, 1.00f, 1.00f), "OPENSIMWHEEL LINUX BRIDGE HUB v0.1.0");
        ImGui::SameLine(vp->WorkSize.x - 210.0f);
        if (ImGui::Button(demo_on ? "FERMA TEST LED" : "AVVIA TEST LED (DEMO)", ImVec2(195, 28))) {
            std::lock_guard<std::mutex> lk(shared.mtx);
            shared.demo_active = !shared.demo_active;
        }

        ImGui::Separator();
        ImGui::Spacing();

        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 led_origin = ImGui::GetCursorScreenPos();
        const float led_spacing = (vp->WorkSize.x - 40.0f) / 15.0f;
        const double pct = (frame.max_rpm > 0.0f) ? std::clamp(frame.rpm / frame.max_rpm, 0.0f, 1.0f) : 0.0f;
        const int lit_leds = static_cast<int>(std::round(pct * 15.0));

        for (int i = 0; i < 15; ++i) {
            const ImVec2 center(led_origin.x + 15.0f + i * led_spacing, led_origin.y + 14.0f);
            ImU32 col = IM_COL32(45, 48, 55, 255);
            if (i < lit_leds) {
                if (i < 5 || i >= 10) {
                    col = IM_COL32(25, 110, 255, 255);
                } else {
                    col = IM_COL32(240, 35, 35, 255);
                }
            }
            draw->AddCircleFilled(center, 10.0f, col);
        }
        ImGui::Dummy(ImVec2(0.0f, 34.0f));
        ImGui::Separator();

        ImGui::Columns(2, "MainCols", true);
        ImGui::Text("STATO SIMULATORE & HARDWARE");
        ImGui::Spacing();
        ImGui::Text("Simulatore: %s", sim_name.c_str());
        ImGui::TextColored(pxn_ok ? ImVec4(0.2f, 0.9f, 0.3f, 1.0f) : ImVec4(0.7f, 0.7f, 0.7f, 1.0f),
                           "Volante PXN VD10 / GT ONE: %s", pxn_ok ? "CONNESSO (SimHub Mode)" : "In ricerca...");
        ImGui::Text("Altro Volante HID: %s", other_wheel.c_str());

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const char* gear_str = (frame.gear < 0) ? "R" : (frame.gear == 0 ? "N" : nullptr);
        char gear_buf[8]{};
        if (gear_str == nullptr) {
            std::snprintf(gear_buf, sizeof(gear_buf), "%d", frame.gear);
            gear_str = gear_buf;
        }

        ImGui::Text("Marcia: %s   |   Velocita: %.0f km/h   |   RPM: %.0f / %.0f",
                    gear_str, static_cast<double>(frame.speed_kmh),
                    static_cast<double>(frame.rpm), static_cast<double>(frame.max_rpm));
        ImGui::Text("Carburante: %.1f L   |   TC: %d   |   ABS: %d   |   DRS: %s",
                    static_cast<double>(frame.fuel_liters), frame.tc, frame.abs,
                    frame.drs_active ? "ATTIVO" : (frame.drs_available ? "PRONTO" : "OFF"));

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::Text("IMPOSTAZIONI RETE & VOLANTE (config.ini)");
        ImGui::InputText("IP Display / Volante Wi-Fi", ip_buf, sizeof(ip_buf));
        ImGui::InputInt("Porta UDP Destinazione", &udp_port_val);
        udp_port_val = std::clamp(udp_port_val, 1024, 65535);
        ImGui::SliderInt("Soglia Cambiata LED (%)", &shift_pct_val, 85, 99);

        bool en_pxn = shared.settings.enable_pxn_hid;
        bool en_f1 = shared.settings.enable_f1_udp;
        ImGui::Checkbox("Abilita USB HID PXN", &en_pxn);
        ImGui::SameLine();
        ImGui::Checkbox("Abilita Uscita F1 UDP (40Hz)", &en_f1);

        if (ImGui::Button("SALVA CONFIGURAZIONE", ImVec2(220, 32))) {
            std::lock_guard<std::mutex> lk(shared.mtx);
            shared.settings.target_ip = ip_buf;
            shared.settings.target_udp_port = static_cast<uint16_t>(udp_port_val);
            shared.settings.shift_led_pct = static_cast<uint8_t>(shift_pct_val);
            shared.settings.enable_pxn_hid = en_pxn;
            shared.settings.enable_f1_udp = en_f1;
            shared.config_dirty = true;
            ini.apply_hub_settings(shared.settings);
            (void)ini.save(config_path);
        }

        ImGui::NextColumn();
        ImGui::Text("WEB DASHBOARD & QR CODE TELEFONO / TABLET");
        ImGui::Spacing();
        ImGui::Combo("Pagina Dashboard", &selected_route, dash_labels.data(), static_cast<int>(dash_labels.size()));

        const std::string full_url = "http://" + lan_ip + ":" +
            std::to_string(shared.settings.http_port) + dash_routes[static_cast<std::size_t>(selected_route)];

        ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.5f, 1.0f), "URL: %s", full_url.c_str());
        ImGui::Spacing();

        if (full_url != cached_qr_url) {
            cached_qr_url = full_url;
            qr_matrix = telemetry::ui::QrMatrix::encode(full_url);
        }

        const int qsz = qr_matrix.size();
        if (qsz > 0) {
            const float cell = 6.5f;
            const float pad = 12.0f;
            const ImVec2 qr_pos = ImGui::GetCursorScreenPos();
            const float box_size = qsz * cell + pad * 2.0f;

            draw->AddRectFilled(qr_pos, ImVec2(qr_pos.x + box_size, qr_pos.y + box_size), IM_COL32(255, 255, 255, 255), 6.0f);
            for (int y = 0; y < qsz; ++y) {
                for (int x = 0; x < qsz; ++x) {
                    if (qr_matrix.module_at(x, y)) {
                        const ImVec2 p0(qr_pos.x + pad + x * cell, qr_pos.y + pad + y * cell);
                        const ImVec2 p1(p0.x + cell, p0.y + cell);
                        draw->AddRectFilled(p0, p1, IM_COL32(15, 18, 22, 255));
                    }
                }
            }
            ImGui::Dummy(ImVec2(box_size, box_size + 8.0f));
        }
        ImGui::TextWrapped("Inquadra il QR Code con lo smartphone o il tablet collegato allo stesso Wi-Fi per aprire subito la telemetria live.");

        ImGui::Columns(1);
        ImGui::End();

        ImGui::Render();
        int display_w = 0, display_h = 0;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.08f, 0.09f, 0.11f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
    }

    running.store(false);
    if (worker.joinable()) {
        worker.join();
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
