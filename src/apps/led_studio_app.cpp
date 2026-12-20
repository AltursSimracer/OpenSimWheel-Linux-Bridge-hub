#include "osw/led_profile.hpp"
#include "osw/led_studio_icon_data.hpp"
#include "osw/output_router.hpp"
#include "osw/udp_socket.hpp"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace {

constexpr const char* DEFAULT_PROFILE_PATH = "wheel_profiles/led_default.ini";

bool color_edit_rgb(const char* label, osw::RgbColor& c) {
    std::array<float, 3> f{
        static_cast<float>(c.r) / 255.0f,
        static_cast<float>(c.g) / 255.0f,
        static_cast<float>(c.b) / 255.0f
    };
    if (ImGui::ColorEdit3(label, f.data(), ImGuiColorEditFlags_NoInputs)) {
        c.r = static_cast<uint8_t>(std::lround(std::clamp(f[0], 0.0f, 1.0f) * 255.0f));
        c.g = static_cast<uint8_t>(std::lround(std::clamp(f[1], 0.0f, 1.0f) * 255.0f));
        c.b = static_cast<uint8_t>(std::lround(std::clamp(f[2], 0.0f, 1.0f) * 255.0f));
        return true;
    }
    return false;
}

void draw_led_preview_bar(const osw::LedFrameOutput& frame, bool limiter_active) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float avail_w = ImGui::GetContentRegionAvail().x;
    const float bar_h = 74.0f;

    draw->AddRectFilled(origin, ImVec2{origin.x + avail_w, origin.y + bar_h}, IM_COL32(18, 20, 24, 255), 10.0f);
    draw->AddRect(origin, ImVec2{origin.x + avail_w, origin.y + bar_h},
                  limiter_active ? IM_COL32(255, 50, 50, 220) : IM_COL32(60, 68, 82, 255), 10.0f, 0, 2.0f);

    const std::size_t count = std::max<std::size_t>(1, frame.active_count);
    const float padding_x = 28.0f;
    const float usable_w = std::max(40.0f, avail_w - padding_x * 2.0f);
    const float step_x = (count > 1) ? (usable_w / static_cast<float>(count - 1)) : 0.0f;
    const float radius = std::clamp((usable_w / static_cast<float>(count)) * 0.34f, 6.0f, 16.0f);
    const float center_y = origin.y + bar_h * 0.5f;

    for (std::size_t i = 0; i < count; ++i) {
        const float cx = (count > 1)
            ? (origin.x + padding_x + static_cast<float>(i) * step_x)
            : (origin.x + avail_w * 0.5f);

        const auto& c = frame.colors[i];
        const bool is_on = (c.r > 0 || c.g > 0 || c.b > 0);

        if (is_on) {
            draw->AddCircleFilled(ImVec2{cx, center_y}, radius * 1.65f, IM_COL32(c.r, c.g, c.b, 55), 24);
            draw->AddCircleFilled(ImVec2{cx, center_y}, radius, IM_COL32(c.r, c.g, c.b, 255), 24);
        } else {
            draw->AddCircleFilled(ImVec2{cx, center_y}, radius, IM_COL32(36, 40, 46, 255), 24);
        }
        draw->AddCircle(ImVec2{cx, center_y}, radius, IM_COL32(90, 98, 112, 180), 24, 1.2f);
    }

    ImGui::Dummy(ImVec2{avail_w, bar_h + 6.0f});
}

void apply_dark_racing_theme() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 6.0f;
    s.FrameRounding = 4.0f;
    s.GrabRounding = 4.0f;
    s.FramePadding = ImVec2{8.0f, 5.0f};
    s.ItemSpacing = ImVec2{8.0f, 7.0f};
    s.Colors[ImGuiCol_WindowBg] = ImVec4{0.08f, 0.09f, 0.11f, 1.00f};
    s.Colors[ImGuiCol_Header] = ImVec4{0.16f, 0.22f, 0.30f, 1.00f};
    s.Colors[ImGuiCol_Button] = ImVec4{0.18f, 0.24f, 0.34f, 1.00f};
    s.Colors[ImGuiCol_ButtonHovered] = ImVec4{0.25f, 0.35f, 0.50f, 1.00f};
    s.Colors[ImGuiCol_SliderGrab] = ImVec4{0.90f, 0.25f, 0.20f, 1.00f};
    s.Colors[ImGuiCol_CheckMark] = ImVec4{0.95f, 0.30f, 0.22f, 1.00f};
}

} // namespace

int main() {
    if (!glfwInit()) return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __linux__
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "opensimwheel-led-studio");
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, "opensimwheel-led-studio");
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "opensimwheel-led-studio");
#endif

    GLFWwindow* window = glfwCreateWindow(1040, 740, "OpenSimWheel LED Studio - RevLED & Flag Configurator", nullptr, nullptr);
    if (!window) {
        glfwTerminate();
        return 1;
    }

    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    apply_dark_racing_theme();

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    GLuint logo_tex = 0;
    glGenTextures(1, &logo_tex);
    glBindTexture(GL_TEXTURE_2D, logo_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F /* GL_CLAMP_TO_EDGE */);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F /* GL_CLAMP_TO_EDGE */);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, osw::LED_ICON_W, osw::LED_ICON_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, osw::LED_ICON_RGBA.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    osw::LedEngine engine{};
    std::filesystem::create_directories("wheel_profiles");
    if (!osw::LedEngine::load_profile(engine.profile_mut(), DEFAULT_PROFILE_PATH)) {
        (void)osw::LedEngine::save_profile(engine.profile(), DEFAULT_PROFILE_PATH);
    }

    osw::MultiProtocolRouter router{};
    osw::UdpSocket dummy_sock{};
    char serial_port_buf[64] = "/dev/ttyACM0";
    bool send_to_hardware = true;
    router.set_led_studio_mode(true);
    router.configure(false, false, 0, serial_port_buf, 115200, true, false);

    osw::DashState sim_state{};
    sim_state.max_rpm = 8500;
    sim_state.rpm = 6800;
    sim_state.gear = "4";
    bool auto_sweep_rpm = false;
    int selected_flag = 0;
    constexpr std::array<const char*, 6> flag_labels{"Nessuna", "Gialla", "Blu", "Rossa", "Bianca", "Verde"};
    constexpr std::array<const char*, 6> flag_codes{"none", "yellow", "blue", "red", "white", "green"};

    std::string status_msg = "Pronto. Profilo caricato da wheel_profiles/led_default.ini";
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        const double now = glfwGetTime();

        if (auto_sweep_rpm) {
            const double wave = 0.5 * (1.0 - std::cos(now * 2.2));
            sim_state.rpm = static_cast<int>(2000.0 + wave * static_cast<double>(sim_state.max_rpm - 2000));
        }
        sim_state.flag = flag_codes[static_cast<std::size_t>(selected_flag)];
        if (sim_state.max_rpm > 0) {
            sim_state.led_pct = static_cast<int>((static_cast<float>(sim_state.rpm) / static_cast<float>(sim_state.max_rpm)) * 100.0f);
        }

        const osw::LedFrameOutput frame = engine.evaluate(sim_state, now);

        if (send_to_hardware) {
            router.set_custom_led_frame(&frame);
            router.maintain_wheel_link(sim_state, false);
        } else {
            router.set_custom_led_frame(nullptr);
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("LED Studio Main", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

        auto& prof = engine.profile_mut();

        ImGui::Image(static_cast<ImTextureID>(static_cast<intptr_t>(logo_tex)), ImVec2{32.0f, 32.0f});
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImVec4{0.95f, 0.35f, 0.25f, 1.0f}, "OPENSIMWHEEL LED STUDIO");
        ImGui::SameLine(300.0f);
        if (ImGui::Button("Preset GT3 (16)")) {
            prof.apply_preset_gt();
            status_msg = "Applicato preset GT3 / Endurance.";
        }
        ImGui::SameLine();
        if (ImGui::Button("Preset Formula (15)")) {
            prof.apply_preset_f1();
            status_msg = "Applicato preset Formula / Open Wheel.";
        }
        ImGui::SameLine();
        if (ImGui::Button("Preset Rally (12)")) {
            prof.apply_preset_rally();
            status_msg = "Applicato preset Rally Center-Out.";
        }
        ImGui::SameLine(ImGui::GetWindowWidth() - 250.0f);
        if (ImGui::Button("Salva Profilo", ImVec2{115.0f, 0.0f})) {
            if (osw::LedEngine::save_profile(prof, DEFAULT_PROFILE_PATH)) {
                status_msg = "Profilo salvato in wheel_profiles/led_default.ini";
            } else {
                status_msg = "Errore durante il salvataggio del profilo!";
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Ricarica", ImVec2{105.0f, 0.0f})) {
            if (osw::LedEngine::load_profile(prof, DEFAULT_PROFILE_PATH)) {
                status_msg = "Profilo ricaricato da disco.";
            }
        }

        ImGui::Separator();
        draw_led_preview_bar(frame, frame.limiter_active);

        if (ImGui::CollapsingHeader("Test Bench Live & Output Volante Reale", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Columns(2, "test_cols", false);

            ImGui::Checkbox("Auto-Sweep RPM (Test continuo)", &auto_sweep_rpm);
            ImGui::BeginDisabled(auto_sweep_rpm);
            ImGui::SliderInt("RPM Simulati", &sim_state.rpm, 0, sim_state.max_rpm);
            ImGui::EndDisabled();
            ImGui::SliderInt("Max RPM Auto", &sim_state.max_rpm, 4000, 18000);

            ImGui::NextColumn();

            ImGui::Checkbox("Pit Limiter", &sim_state.in_pit);
            ImGui::SameLine();
            bool drs_on = sim_state.drs > 0;
            if (ImGui::Checkbox("DRS", &drs_on)) sim_state.drs = drs_on ? 1 : 0;
            ImGui::SameLine();
            bool spot_l = sim_state.spotter_left > 0;
            if (ImGui::Checkbox("Spotter SX", &spot_l)) sim_state.spotter_left = spot_l ? 1 : 0;
            ImGui::SameLine();
            bool spot_r = sim_state.spotter_right > 0;
            if (ImGui::Checkbox("Spotter DX", &spot_r)) sim_state.spotter_right = spot_r ? 1 : 0;

            ImGui::Combo("Bandiera Gara", &selected_flag, flag_labels.data(), static_cast<int>(flag_labels.size()));

            ImGui::SetNextItemWidth(160.0f);
            ImGui::InputText("Porta Seriale", serial_port_buf, sizeof(serial_port_buf));
            ImGui::SameLine();
            if (ImGui::Checkbox("Invia al Volante Reale (HID + Seriale)", &send_to_hardware)) {
                router.set_led_studio_mode(send_to_hardware);
                if (send_to_hardware) {
                    router.configure(false, false, 0, serial_port_buf, 115200, true, true);
                }
            }

            ImGui::Columns(1);
        }

        ImGui::Separator();
        if (ImGui::BeginTabBar("LedConfigTabs")) {
            if (ImGui::BeginTabItem("1. Configurazione Barra & Limitatore")) {
                int led_cnt = static_cast<int>(prof.led_count);
                if (ImGui::SliderInt("Numero LED Fisici", &led_cnt, 1, static_cast<int>(osw::MAX_WHEEL_LEDS))) {
                    prof.led_count = static_cast<uint8_t>(led_cnt);
                }

                int bright = static_cast<int>(prof.brightness_pct);
                if (ImGui::SliderInt("Luminosita' Globale (%)", &bright, 5, 100)) {
                    prof.brightness_pct = static_cast<uint8_t>(bright);
                }

                int dir_idx = static_cast<int>(prof.direction);
                const char* dir_items[3] = {"Sinistra -> Destra (GT)", "Centro -> Esterno", "Bordi -> Centro (F1)"};
                if (ImGui::Combo("Direzione Riempimento", &dir_idx, dir_items, 3)) {
                    prof.direction = static_cast<osw::LedDirection>(dir_idx);
                }

                ImGui::Spacing();
                ImGui::TextColored(ImVec4{0.95f, 0.70f, 0.20f, 1.0f}, "Shift Point & Limitatore");
                ImGui::SliderFloat("Soglia Cambio Marcia (% RPM)", &prof.limiter_rpm_pct, 80.0f, 100.0f, "%.1f%%");
                ImGui::SliderFloat("Frequenza Lampeggio (Hz)", &prof.limiter_blink_hz, 2.0f, 25.0f, "%.1f Hz");
                color_edit_rgb("Colore Flash Limitatore", prof.limiter_color);
                ImGui::SameLine();
                ImGui::Checkbox("Lampeggio Alternato (Pari/Dispari)", &prof.limiter_alternate);

                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("2. Mappatura Singolo LED")) {
                if (ImGui::Button("Distribuisci Soglie Lineari (75% -> 97%)")) {
                    const std::size_t cnt = std::max<std::size_t>(1, prof.led_count);
                    for (std::size_t i = 0; i < cnt; ++i) {
                        const float ratio = (cnt > 1) ? (static_cast<float>(i) / static_cast<float>(cnt - 1)) : 1.0f;
                        prof.leds[i].trigger_rpm_pct = 75.0f + ratio * 22.0f;
                    }
                }

                ImGui::BeginChild("LedListScroll", ImVec2{0.0f, -35.0f}, true);
                for (std::size_t i = 0; i < prof.led_count; ++i) {
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::Text("LED #%02zu", i + 1);
                    ImGui::SameLine(90.0f);
                    color_edit_rgb("##col", prof.leds[i].color);
                    ImGui::SameLine(145.0f);
                    ImGui::SetNextItemWidth(260.0f);
                    ImGui::SliderFloat("Soglia RPM", &prof.leds[i].trigger_rpm_pct, 40.0f, 99.5f, "%.1f%%");
                    ImGui::PopID();
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("3. Bandiere, Pit Limiter & Spotter")) {
                ImGui::Checkbox("Abilita Lampeggio Pit Limiter", &prof.enable_pit_limiter);
                ImGui::SliderFloat("Velocita' Lampeggio Pit (Hz)", &prof.pit_blink_hz, 1.0f, 15.0f, "%.1f Hz");
                color_edit_rgb("Colore Pit A", prof.pit_color_a);
                ImGui::SameLine();
                color_edit_rgb("Colore Pit B", prof.pit_color_b);

                ImGui::Separator();

                int fmode = static_cast<int>(prof.flag_mode);
                const char* fmode_items[3] = {"Disabilitate", "Intera Barra LED", "Solo LED Esterni (SX/DX)"};
                if (ImGui::Combo("Visualizzazione Bandiere", &fmode, fmode_items, 3)) {
                    prof.flag_mode = static_cast<osw::FlagOverrideMode>(fmode);
                }

                int edges = static_cast<int>(prof.edge_led_count);
                if (ImGui::SliderInt("Numero LED Laterali (Flag/Spotter)", &edges, 1, 6)) {
                    prof.edge_led_count = static_cast<uint8_t>(edges);
                }

                ImGui::Checkbox("Abilita Avviso Spotter (Auto affiancata)", &prof.enable_spotter);
                ImGui::SameLine();
                color_edit_rgb("Colore Spotter", prof.spotter_color);

                ImGui::Separator();
                ImGui::Checkbox("Indicatore DRS Attivo (LED Centrali)", &prof.enable_drs_led);
                ImGui::SameLine();
                color_edit_rgb("Colore DRS", prof.drs_color);

                ImGui::Checkbox("Flash Intervento TC / ABS", &prof.enable_tc_abs_flash);
                ImGui::SameLine();
                color_edit_rgb("Colore TC", prof.tc_color);
                ImGui::SameLine();
                color_edit_rgb("Colore ABS", prof.abs_color);

                ImGui::Separator();
                ImGui::TextColored(ImVec4{0.35f, 0.75f, 1.00f, 1.0f}, "Retroilluminazione 18 Tasti (PXN GT-One)");
                color_edit_rgb("Colore Base Tasti", prof.btn_color);
                ImGui::SameLine();
                ImGui::Checkbox("Reazione Tasti a Pit / Bandiere", &prof.btn_react_flags);
                int btn_b = static_cast<int>(prof.btn_brightness_pct);
                if (ImGui::SliderInt("Luminosita' Tasti (%)", &btn_b, 0, 100)) {
                    prof.btn_brightness_pct = static_cast<uint8_t>(btn_b);
                }

                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
        }

        ImGui::SetCursorPosY(ImGui::GetWindowHeight() - 28.0f);
        ImGui::Separator();
        if (router.is_wheel_connected()) {
            ImGui::TextColored(ImVec4{0.20f, 0.90f, 0.35f, 1.0f}, "[HW CONNESSO]");
        } else {
            ImGui::TextColored(ImVec4{0.95f, 0.65f, 0.15f, 1.0f}, "[HW NON RILEVATO / OCCUPATO DA HUB]");
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Stato: %s | Bitmask MCU: 0x%04X", status_msg.c_str(), static_cast<unsigned int>(frame.led_bits));

        ImGui::End();

        ImGui::Render();
        int display_w = 0;
        int display_h = 0;
        glfwGetFramebufferSize(window, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.08f, 0.09f, 0.11f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(window);
    }

    if (logo_tex != 0) glDeleteTextures(1, &logo_tex);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
