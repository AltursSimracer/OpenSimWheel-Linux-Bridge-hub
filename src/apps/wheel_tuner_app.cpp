#include "osw/cockpit_theme.hpp"
#include "osw/i18n.hpp"
#include "osw/ini_config.hpp"
#include "osw/output_router.hpp"
#include "osw/wheel_tuner.hpp"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include "osw/user_paths.hpp"
#include <string>

namespace fs = std::filesystem;

namespace {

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

void draw_pedal_curve_preview(const osw::PedalCalib& p, ImVec2 size, ImU32 col) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), IM_COL32(14, 20, 32, 255), 5.0f);
    dl->AddRect(pos, ImVec2(pos.x + size.x, pos.y + size.y), IM_COL32(55, 85, 120, 140), 5.0f);

    // Diagonale lineare di riferimento
    dl->AddLine(ImVec2(pos.x + 2, pos.y + size.y - 2),
                ImVec2(pos.x + size.x - 2, pos.y + 2),
                IM_COL32(90, 105, 130, 90), 1.0f);

    const int steps = 32;
    const float usable = std::max(0.05f, 1.0f - p.dz_low - p.dz_high);
    const float g = std::clamp(p.gamma, 0.40f, 3.00f);

    ImVec2 prev{};
    for (int i = 0; i <= steps; ++i) {
        const float x_in = static_cast<float>(i) / static_cast<float>(steps);
        const float lin = std::clamp((x_in - p.dz_low) / usable, 0.0f, 1.0f);
        const float y_out = std::pow(lin, g);
        const ImVec2 pt(pos.x + 2 + x_in * (size.x - 4),
                        pos.y + size.y - 2 - y_out * (size.y - 4));
        if (i > 0) dl->AddLine(prev, pt, col, 2.2f);
        prev = pt;
    }

    // Punto live attuale sulla curva
    const float span = std::max(1.0f, static_cast<float>(p.cal_max - p.cal_min));
    const float raw_in = std::clamp(static_cast<float>(p.raw - p.cal_min) / span, 0.0f, 1.0f);
    const ImVec2 dot(pos.x + 2 + raw_in * (size.x - 4),
                     pos.y + size.y - 2 - p.norm * (size.y - 4));
    dl->AddCircleFilled(dot, 4.2f, IM_COL32(255, 230, 80, 255));

    ImGui::Dummy(size);
}

} // namespace

int main(int argc, char** argv) {
    const fs::path root_dir = resolve_root_dir(argc > 0 ? argv[0] : nullptr);
    const fs::path cfg_path = osw::paths::user_data_dir() / "config.ini";
    const fs::path lang_dir = root_dir / "lang";
    const fs::path prof_dir = root_dir / "wheel_profiles";
    std::error_code ec;
    fs::create_directories(prof_dir, ec);
    char prof_name_buf[64] = "GT3_540";

    osw::IniConfig cfg;
    (void)cfg.load(cfg_path.string());

    osw::I18nManager i18n;
    i18n.scan_directory(lang_dir);
    (void)i18n.set_language(cfg.get("SETTINGS", "language", "it"));

    osw::MultiProtocolRouter router;
    router.configure(false, false, 20778, "auto", 115200, true, false);

    osw::WheelTuner tuner;
    tuner.load_from_config(cfg);

    #ifndef _WIN32
    osw::theme::prepare_centered_glfw();
#endif
    if (!glfwInit()) return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    #ifdef GLFW_X11_CLASS_NAME
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "opensimwheel-wheel-tuner");
#endif
#ifdef GLFW_WAYLAND_APP_ID
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "opensimwheel-wheel-tuner");
#endif
    GLFWwindow* win = glfwCreateWindow(1140, 840, "OpenSimWheel - Wheel & Pedal Tuner", nullptr, nullptr);
    if (!win) {
        glfwDefaultWindowHints();
        win = glfwCreateWindow(1140, 840, "OpenSimWheel Tool", nullptr, nullptr);
    }
    if (!win) {
        glfwDefaultWindowHints();
        win = glfwCreateWindow(1140, 840, "OpenSimWheel Tool", nullptr, nullptr);
    }
    if (!win) {
        glfwTerminate();
        return 1;
    }
    osw::theme::center_window(win, 1140, 840);
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    osw::theme::load_crisp_font(19.5f);
    osw::theme::apply_cockpit_3d();

    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    std::string feedback_msg;
    bool prev_f10 = false;

    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();
        const bool cur_f10 = (glfwGetKey(win, GLFW_KEY_F10) == GLFW_PRESS);
        if (cur_f10 && !prev_f10 && !tuner.is_autocenter_running()) {
            tuner.start_ffb_autocenter();
        }
        prev_f10 = cur_f10;
        tuner.tick(router, cfg, cfg_path.string());

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("##WheelTunerMain", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

        osw::theme::draw_cockpit_banner(
            i18n.tr_cstr("wt_title", "OSW WHEEL & PEDAL TUNER (STANDALONE)"),
            tuner.wheel_name().c_str(),
            tuner.is_wheel_connected()
        );

        // Barra superiore: Selezione lingua dinamica (da lang/*.ini) + Riscansione Hardware
        ImGui::SetNextItemWidth(200.0f);
        const auto& langs = i18n.languages();
        std::string cur_lang_label = i18n.current_code();
        for (const auto& l : langs) {
            if (l.code == i18n.current_code()) { cur_lang_label = l.name; break; }
        }
        if (ImGui::BeginCombo(i18n.tr_cstr("language", "Lingua"), cur_lang_label.c_str())) {
            for (const auto& l : langs) {
                const bool sel = (l.code == i18n.current_code());
                if (ImGui::Selectable(l.name.c_str(), sel)) {
                    i18n.set_language(l.code);
                    cfg.set("SETTINGS", "language", l.code);
                    (void)cfg.save(cfg_path.string());
                }
                if (sel) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Rescan USB / evdev")) {
            tuner.rescan_devices();
        }
        ImGui::SameLine();
        ImGui::Text(" | %s:", i18n.tr_cstr("wt_profiles", "Profili"));
        ImGui::SameLine();
        if (ImGui::SmallButton("GT3 (540)")) { tuner.hw_angle_deg = 540; tuner.soft_lock_strength = 85; std::snprintf(prof_name_buf, sizeof(prof_name_buf), "GT3_540"); }
        ImGui::SameLine();
        if (ImGui::SmallButton("F1 (360)")) { tuner.hw_angle_deg = 360; tuner.soft_lock_strength = 95; std::snprintf(prof_name_buf, sizeof(prof_name_buf), "Formula_360"); }
        ImGui::SameLine();
        if (ImGui::SmallButton("Rally (900)")) { tuner.hw_angle_deg = 900; tuner.soft_lock_strength = 75; std::snprintf(prof_name_buf, sizeof(prof_name_buf), "Rally_900"); }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(130.0f);
        ImGui::InputText("##ProfName", prof_name_buf, sizeof(prof_name_buf));
        ImGui::SameLine();
        if (ImGui::SmallButton(i18n.tr_cstr("wt_prof_save", "Salva Profilo"))) {
            osw::IniConfig pcfg;
            tuner.save_to_config(pcfg, (prof_dir / (std::string(prof_name_buf) + ".ini")).string());
            feedback_msg = i18n.tr("wt_saved_ok", "Profilo salvato!");
        }
        if (fs::exists(prof_dir, ec) && fs::is_directory(prof_dir, ec))
        for (const auto& entry : fs::directory_iterator(prof_dir, ec)) {
            if (entry.path().extension() == ".ini") {
                const std::string stem = entry.path().stem().string();
                ImGui::SameLine();
                if (ImGui::SmallButton(stem.c_str())) {
                    osw::IniConfig pcfg;
                    if (pcfg.load(entry.path().string())) {
                        tuner.load_from_config(pcfg);
                        std::snprintf(prof_name_buf, sizeof(prof_name_buf), "%s", stem.c_str());
                    }
                }
            }
        }

        ImGui::Spacing();

        // SEZIONE 1: VOLANTE & FORCE FEEDBACK
        const float wt_avail_h = ImGui::GetContentRegionAvail().y;
        const float wheel_card_h = std::max(375.0f, wt_avail_h * 0.50f);
        ImGui::BeginChild("##WheelCard", ImVec2(0, wheel_card_h), true);
        ImGui::TextColored(ImVec4(0.25f, 0.85f, 1.0f, 1.0f), "%s",
            i18n.tr_cstr("wt_wheel_sec", "BASE VOLANTE & FORCE FEEDBACK"));
        ImGui::Separator();

        ImGui::Text("%s: %s (%s)",
            i18n.tr_cstr("wt_wheel_dev", "Dispositivo Sterzo"),
            tuner.wheel_name().c_str(),
            tuner.is_wheel_connected() ? i18n.tr_cstr("connected", "Connesso")
                                       : i18n.tr_cstr("disconnected", "Non Rilevato"));

        const float live_deg = tuner.live_deg();
        const float half_ang = std::max(90.0f, static_cast<float>(tuner.hw_angle_deg) * 0.5f);

        ImGui::BeginTable("##WheelGrid", 3, ImGuiTableFlags_SizingStretchProp);
        ImGui::TableSetupColumn("Gauge", ImGuiTableColumnFlags_WidthFixed, 165.0f);
        ImGui::TableSetupColumn("Col1", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Col2", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        osw::theme::draw_steering_wheel_gauge(live_deg, half_ang, 58.0f);
        ImGui::TableSetColumnIndex(1);
        ImGui::SliderInt(i18n.tr_cstr("wt_angle", "Angolo Sterzo (deg)"), &tuner.hw_angle_deg, 180, 1440);
        ImGui::SliderInt(i18n.tr_cstr("wt_torque", "Forza FFB (%)"), &tuner.hw_torque_pct, 10, 100);
        ImGui::Checkbox(i18n.tr_cstr("wt_softlock_en", "Abilita Soft-Lock"), &tuner.soft_lock_enabled);
        if (tuner.soft_lock_enabled) {
            ImGui::SliderInt(i18n.tr_cstr("wt_softlock_str", "Durezza Soft-Lock (%)"), &tuner.soft_lock_strength, 10, 100);
        }

        ImGui::TableSetColumnIndex(2);
        ImGui::Checkbox(i18n.tr_cstr("wt_ac_on_start", "Centratura Automatica all'Avvio"), &tuner.auto_center_on_start);
        ImGui::Checkbox(i18n.tr_cstr("wt_idle_spring", "Molla Ritorno al Centro Continua"), &tuner.idle_spring_enabled);
        if (tuner.idle_spring_enabled) {
            ImGui::SliderInt(i18n.tr_cstr("wt_idle_spring_str", "Forza Molla Ritorno (%)"), &tuner.idle_spring_strength, 5, 100);
        }
        ImGui::SliderFloat(i18n.tr_cstr("wt_offset_deg", "Offset Zero Software"), &tuner.sw_offset_deg, -45.0f, 45.0f, "%.1f deg");
        ImGui::SliderInt(i18n.tr_cstr("wt_led_start", "Inizio LED RPM (%)"), &tuner.led_start_pct, 20, 85);
        ImGui::SliderInt(i18n.tr_cstr("wt_led_shift", "Soglia Cambiata (%)"), &tuner.led_shift_pct, 75, 100);
        ImGui::EndTable();

        ImGui::Spacing();
        if (tuner.is_autocenter_running()) {
            ImGui::BeginDisabled();
            ImGui::Button(i18n.tr_cstr("wt_btn_autocenter", "AUTO-CENTRATURA FFB + ZERO HARDWARE [F10]"), ImVec2(340, 34));
            ImGui::EndDisabled();
        } else {
            osw::theme::push_primary_button();
            if (ImGui::Button(i18n.tr_cstr("wt_btn_autocenter", "AUTO-CENTRATURA FFB + ZERO HARDWARE [F10]"), ImVec2(410, 40))) {
                tuner.start_ffb_autocenter();
            }
            osw::theme::pop_primary_button();
        }
        ImGui::SameLine();
        if (ImGui::Button(i18n.tr_cstr("wt_btn_set_zero", "Imposta Posizione Attuale come 0.0°"), ImVec2(280, 34))) {
            tuner.sw_offset_deg = tuner.raw_deg();
            (void)router.write_pxn_hardware_center();
            tuner.save_to_config(cfg, cfg_path.string());
            feedback_msg = i18n.tr("wt_saved_ok", "Zero 0.0° salvato!");
        }
        ImGui::SameLine();
        if (ImGui::Button(i18n.tr_cstr("wt_btn_test_ffb", "Test Impulso FFB"), ImVec2(200, 40))) {
            tuner.pulse_ffb_test();
        }
        ImGui::EndChild();

        ImGui::Spacing();

        // SEZIONE 2: PEDALIERA & CURVE GAMMA
        ImGui::BeginChild("##PedalsCard", ImVec2(0, 0.0f), true);
        ImGui::TextColored(ImVec4(0.25f, 0.95f, 0.55f, 1.0f), "%s (%s)",
            i18n.tr_cstr("wt_pedals_sec", "CALIBRAZIONE PEDALIERA & CURVE"),
            tuner.pedals_name().c_str());
        ImGui::Separator();

        const std::array<const char*, 3> p_names{
            i18n.tr_cstr("wt_pedal_throttle", "Acceleratore"),
            i18n.tr_cstr("wt_pedal_brake", "Freno"),
            i18n.tr_cstr("wt_pedal_clutch", "Frizione")
        };
        const std::array<ImU32, 3> p_cols{
            IM_COL32(45, 225, 110, 255),
            IM_COL32(240, 65, 65, 255),
            IM_COL32(55, 175, 250, 255)
        };

        ImGui::Columns(3, nullptr, true);
        for (std::size_t i = 0; i < 3; ++i) {
            ImGui::PushID(static_cast<int>(i));
            auto& ped = tuner.pedals[i];
            ImGui::Text("%s (Raw: %d)", p_names[i], ped.raw);
            char pct_txt[32];
            std::snprintf(pct_txt, sizeof(pct_txt), "%.1f %%", static_cast<double>(ped.norm * 100.0f));
            ImGui::ProgressBar(ped.norm, ImVec2(-1.0f, 18.0f), pct_txt);

            draw_pedal_curve_preview(ped, ImVec2(ImGui::GetContentRegionAvail().x, 86.0f), p_cols[i]);

            if (ImGui::Button(i18n.tr_cstr("wt_cal_min", "Min (Riposo)"), ImVec2(-1.0f, 0.0f))) {
                ped.cal_min = ped.raw;
            }
            if (ImGui::Button(i18n.tr_cstr("wt_cal_max", "Max (100%)"), ImVec2(-1.0f, 0.0f))) {
                ped.cal_max = ped.raw;
            }
            ImGui::SliderFloat("DZ Low", &ped.dz_low, 0.0f, 0.25f, "%.2f");
            ImGui::SliderFloat("DZ High", &ped.dz_high, 0.0f, 0.25f, "%.2f");
            ImGui::SliderFloat("Gamma", &ped.gamma, 0.40f, 3.00f, "%.2f");
            ImGui::PopID();
            ImGui::TableSetColumnIndex(2);
        }
        ImGui::Columns(1);
        ImGui::EndChild();

        ImGui::Spacing();
        if (ImGui::Button(i18n.tr_cstr("save", "Salva Configurazione"), ImVec2(220, 34))) {
            tuner.save_to_config(cfg, cfg_path.string());
            feedback_msg = i18n.tr("wt_saved_ok", "Configurazione salvata!");
        }
        ImGui::SameLine();
        const std::string& st_msg = !tuner.status_message().empty() ? tuner.status_message() : feedback_msg;
        if (!st_msg.empty()) {
            ImGui::TextColored(ImVec4(0.95f, 0.85f, 0.30f, 1.0f), "%s", st_msg.c_str());
        }

        ImGui::End();

        ImGui::Render();
        int display_w = 0, display_h = 0;
        glfwGetFramebufferSize(win, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.04f, 0.05f, 0.08f, 1.0f);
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
