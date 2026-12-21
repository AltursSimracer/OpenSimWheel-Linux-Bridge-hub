#include "osw/cockpit_theme.hpp"
#include "osw/dash_layout.hpp"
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
#include <cstring>
#include <filesystem>
#include "osw/user_paths.hpp"
#include <string>
#include <string_view>
#include <vector>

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

void update_simulated_telemetry(osw::DashState& st, double t) {
    st.sim = "PREVIEW_SIM";
    const double cycle = std::fmod(t, 12.0);
    const int gear_num = std::clamp(static_cast<int>(cycle / 2.0) + 1, 1, 6);
    const double gear_frac = std::fmod(cycle, 2.0) / 2.0;
    st.gear = std::to_string(gear_num);
    st.max_rpm = 8500;
    st.rpm = static_cast<int>(4200.0 + gear_frac * 4250.0);
    st.speed = static_cast<int>(70.0 + (gear_num - 1) * 38.0 + gear_frac * 36.0);
    st.fuel = 42.6 - std::fmod(t * 0.05, 10.0);
    st.fuel_laps = 18.4;
    st.tc = 3;
    st.abs = 2;
    st.brake_bias = 56.5;
    st.throttle = (gear_frac < 0.88) ? 100.0 : 0.0;
    st.brake = (gear_frac >= 0.88) ? 85.0 : 0.0;
    st.cur_lap = std::fmod(t, 95.0);
    st.best_lap = 91.432;
    st.last_lap = 91.885;
    st.tyre_fl = 78.0 + std::sin(t) * 4.0;
    st.tyre_fr = 81.0 + std::cos(t) * 4.0;
    st.tyre_rl = 74.0;
    st.tyre_rr = 76.0;
    st.tyre_press = {26.8, 27.1, 26.4, 26.5};
}

void parse_openjson_packet(std::string_view json, osw::DashState& st) {
    auto extract_num = [&](std::string_view key, double def) -> double {
        const std::string pat = "\"" + std::string(key) + "\":";
        const auto pos = json.find(pat);
        if (pos == std::string_view::npos) return def;
        std::size_t idx = pos + pat.size();
        while (idx < json.size() && (json[idx] == ' ' || json[idx] == '\"')) ++idx;
        double val = def;
        if (auto [p, ec] = std::from_chars(json.data() + idx, json.data() + json.size(), val); ec == std::errc()) {
            return val;
        }
        return def;
    };
    st.rpm = static_cast<int>(extract_num("rpm", st.rpm));
    st.max_rpm = std::max(1000, static_cast<int>(extract_num("max_rpm", st.max_rpm)));
    st.speed = static_cast<int>(extract_num("speed", st.speed));
    const int g = static_cast<int>(extract_num("gear", 0));
    st.gear = (g < 0) ? "R" : (g == 0 ? "N" : std::to_string(g));
    st.fuel = extract_num("fuel", st.fuel);
    st.tc = static_cast<int>(extract_num("tc", st.tc));
    st.abs = static_cast<int>(extract_num("abs", st.abs));
    st.brake_bias = extract_num("brake_bias", st.brake_bias);
    st.throttle = extract_num("throttle", st.throttle);
    st.brake = extract_num("brake", st.brake);
}

void draw_dash_widget(ImDrawList* dl, ImVec2 origin, const osw::DashWidget& w,
                      const osw::DashState& st, bool selected, bool edit_mode) {
    const ImVec2 p0(origin.x + w.x, origin.y + w.y);
    const ImVec2 p1(p0.x + w.w, p0.y + w.h);

    dl->AddRectFilled(p0, p1, IM_COL32(16, 22, 34, 240), 8.0f);
    dl->AddRect(p0, p1, selected ? IM_COL32(250, 204, 21, 255) : w.accent_rgba, 8.0f, 0, selected ? 2.2f : 1.3f);

    if (edit_mode) {
        dl->AddTriangleFilled(
            ImVec2(p1.x - 14.0f, p1.y - 2.0f),
            ImVec2(p1.x - 2.0f, p1.y - 14.0f),
            ImVec2(p1.x - 2.0f, p1.y - 2.0f),
            IM_COL32(250, 204, 21, 220)
        );
    }

    const float rpm_ratio = (st.max_rpm > 0)
        ? std::clamp(static_cast<float>(st.rpm) / static_cast<float>(st.max_rpm), 0.0f, 1.0f)
        : 0.0f;

    char buf[128]{};
    ImFont* font = ImGui::GetFont();
    const float base_sz = ImGui::GetFontSize();

    switch (w.type) {
        case osw::DashWidgetType::RpmLedBar: {
            constexpr int n_leds = 15;
            const float pad = 8.0f;
            const float step = (w.w - pad * 2.0f) / static_cast<float>(n_leds);
            const float r = std::min((w.h - 12.0f) * 0.45f, step * 0.36f);
            for (int i = 0; i < n_leds; ++i) {
                const float thr = 0.45f + (static_cast<float>(i) / static_cast<float>(n_leds)) * 0.52f;
                const bool on = (rpm_ratio >= thr);
                ImU32 col = IM_COL32(35, 45, 60, 255);
                if (on) {
                    if (i < 5) col = IM_COL32(34, 225, 95, 255);
                    else if (i < 10) col = IM_COL32(250, 204, 21, 255);
                    else col = IM_COL32(239, 68, 68, 255);
                }
                dl->AddCircleFilled(ImVec2(p0.x + pad + step * (static_cast<float>(i) + 0.5f), p0.y + w.h * 0.5f), r, col, 16);
            }
            break;
        }
        case osw::DashWidgetType::GearBox: {
            dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), w.accent_rgba, w.label.c_str());
            const char* g_str = st.gear.empty() ? "N" : st.gear.c_str();
            const float g_sz = std::min(w.h * 0.72f, base_sz * w.font_scale * 1.9f);
            const ImVec2 ts = font->CalcTextSizeA(g_sz, FLT_MAX, 0.0f, g_str);
            const ImU32 g_col = (rpm_ratio >= 0.94f) ? IM_COL32(239, 68, 68, 255) : IM_COL32(248, 250, 252, 255);
            dl->AddText(font, g_sz, ImVec2(p0.x + (w.w - ts.x) * 0.5f, p0.y + (w.h - ts.y) * 0.56f), g_col, g_str);
            break;
        }
        case osw::DashWidgetType::SpeedBox: {
            dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), w.accent_rgba, w.label.c_str());
            std::snprintf(buf, sizeof(buf), "%d", st.speed);
            const float sz = base_sz * w.font_scale * 1.45f;
            dl->AddText(font, sz, ImVec2(p0.x + 14.0f, p0.y + w.h * 0.34f), IM_COL32(255, 255, 255, 255), buf);
            break;
        }
        case osw::DashWidgetType::RpmBox: {
            dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), w.accent_rgba, w.label.c_str());
            std::snprintf(buf, sizeof(buf), "%d", st.rpm);
            const float sz = base_sz * w.font_scale * 1.35f;
            dl->AddText(font, sz, ImVec2(p0.x + 14.0f, p0.y + w.h * 0.34f), w.accent_rgba, buf);
            break;
        }
        case osw::DashWidgetType::FuelBox: {
            dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), w.accent_rgba, w.label.c_str());
            std::snprintf(buf, sizeof(buf), "%.1f L\n~%.1f laps", st.fuel, st.fuel_laps);
            dl->AddText(font, base_sz * w.font_scale, ImVec2(p0.x + 12.0f, p0.y + 30.0f), IM_COL32(240, 248, 255, 255), buf);
            break;
        }
        case osw::DashWidgetType::TyresFourBox: {
            dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), w.accent_rgba, w.label.c_str());
            const char* tags[4] = {"FL", "FR", "RL", "RR"};
            const double temps[4] = {st.tyre_fl, st.tyre_fr, st.tyre_rl, st.tyre_rr};
            for (std::size_t i = 0; i < 4; ++i) {
                const float col_x = p0.x + 12.0f + static_cast<float>(i % 2) * (w.w * 0.48f);
                const float row_y = p0.y + 28.0f + static_cast<float>(i / 2) * ((w.h - 32.0f) * 0.5f);
                std::snprintf(buf, sizeof(buf), "%s %.0fC\n%.1f psi", tags[i], temps[i], st.tyre_press[i]);
                dl->AddText(font, base_sz * 0.95f, ImVec2(col_x, row_y), IM_COL32(220, 245, 230, 255), buf);
            }
            break;
        }
        case osw::DashWidgetType::PedalsBar: {
            dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), w.accent_rgba, w.label.c_str());
            const float bw = w.w - 24.0f;
            const float thr_w = bw * std::clamp(static_cast<float>(st.throttle / 100.0), 0.0f, 1.0f);
            const float brk_w = bw * std::clamp(static_cast<float>(st.brake / 100.0), 0.0f, 1.0f);
            dl->AddRectFilled(ImVec2(p0.x + 12.0f, p0.y + 30.0f), ImVec2(p0.x + 12.0f + thr_w, p0.y + 46.0f), IM_COL32(34, 225, 95, 255), 3.0f);
            dl->AddRectFilled(ImVec2(p0.x + 12.0f, p0.y + 52.0f), ImVec2(p0.x + 12.0f + brk_w, p0.y + 68.0f), IM_COL32(239, 68, 68, 255), 3.0f);
            break;
        }
        case osw::DashWidgetType::LapTimesBox: {
            dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), w.accent_rgba, w.label.c_str());
            std::snprintf(buf, sizeof(buf), "CUR: %.2fs\nBEST: %.3fs", st.cur_lap, st.best_lap);
            dl->AddText(font, base_sz * w.font_scale, ImVec2(p0.x + 12.0f, p0.y + 30.0f), IM_COL32(230, 245, 255, 255), buf);
            break;
        }
        case osw::DashWidgetType::ElectronicsBox: {
            dl->AddText(ImVec2(p0.x + 10.0f, p0.y + 6.0f), w.accent_rgba, w.label.c_str());
            std::snprintf(buf, sizeof(buf), "TC:%d  ABS:%d\nBB: %.1f%%", st.tc, st.abs, st.brake_bias);
            dl->AddText(font, base_sz * w.font_scale, ImVec2(p0.x + 12.0f, p0.y + 30.0f), IM_COL32(255, 230, 180, 255), buf);
            break;
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    const fs::path root_dir = resolve_root_dir(argc > 0 ? argv[0] : nullptr);
    const fs::path cfg_path = osw::paths::user_data_dir() / "config.ini";
    const fs::path lang_dir = root_dir / "lang";
    const fs::path dash_dir = root_dir / "dashboards";
    std::error_code ec;
    fs::create_directories(dash_dir, ec);

    osw::IniConfig cfg;
    (void)cfg.load(cfg_path.string());

    osw::I18nManager i18n;
    i18n.scan_directory(lang_dir);
    (void)i18n.set_language(cfg.get("SETTINGS", "language", "it"));

    if (!fs::exists(dash_dir / "GT3_Pro.ini", ec)) {
        (void)osw::DashTemplate::make_default_gt3().save_to_ini(dash_dir / "GT3_Pro.ini");
    }
    if (!fs::exists(dash_dir / "Formula_OLED.ini", ec)) {
        (void)osw::DashTemplate::make_default_formula().save_to_ini(dash_dir / "Formula_OLED.ini");
    }

    osw::DashTemplate tpl = osw::DashTemplate::make_default_gt3();
    int selected_idx = 0;
    int dragging_idx = -1;
    bool resizing = false;
    ImVec2 drag_offset{};

    bool edit_mode = true;
    bool sim_preview = true;
    char tpl_name_buf[64] = "GT3_Pro";

    osw::UdpSocket udp_rx;
    (void)udp_rx.bind("0.0.0.0", 20778);
    udp_rx.set_non_blocking(true);
    std::array<uint8_t, 2048> rx_buf{};
    osw::DashState state{};

    #ifndef _WIN32
    osw::theme::prepare_centered_glfw();
#endif
    if (!glfwInit()) return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    #ifdef GLFW_X11_CLASS_NAME
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "opensimwheel-dash-studio");
#endif
#ifdef GLFW_WAYLAND_APP_ID
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "opensimwheel-dash-studio");
#endif
    GLFWwindow* win = glfwCreateWindow(1260, 760, "OpenSimWheel - Dash Studio (Standalone)", nullptr, nullptr);
    if (!win) { glfwTerminate(); return 1; }
    osw::theme::center_window(win, 1260, 760);
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    osw::theme::load_crisp_font(19.0f);
    osw::theme::apply_cockpit_3d();

    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    std::string status_msg;
    double last_http_poll = 0.0;

    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();

        if (sim_preview) {
            update_simulated_telemetry(state, glfwGetTime());
        } else {
            int n = 0;
            while ((n = udp_rx.recv_from(rx_buf.data(), rx_buf.size())) > 0) {
                parse_openjson_packet(std::string_view(reinterpret_cast<const char*>(rx_buf.data()), static_cast<std::size_t>(n)), state);
            }
            const double now_t = glfwGetTime();
            if ((now_t - last_http_poll) >= 0.05) {
                last_http_poll = now_t;
                const std::string body = osw::fetch_local_hub_telemetry(8080);
                if (!body.empty()) parse_openjson_packet(body, state);
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("##DashStudioMain", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

        if (edit_mode) {
            osw::theme::draw_cockpit_banner(
                i18n.tr_cstr("ds_title", "OSW DASH STUDIO - GENERATORE & PLAYER DASHBOARD"),
                tpl.name.c_str(),
                true
            );
        }

        ImGui::SetNextItemWidth(160.0f);
        if (ImGui::BeginCombo(i18n.tr_cstr("language", "Lingua"), i18n.current_code().c_str())) {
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
        if (ImGui::Button(edit_mode ? i18n.tr_cstr("ds_mode_live", "Modalità Gara (Player)")
                                    : i18n.tr_cstr("ds_mode_edit", "Modalità Editor (Drag & Drop)"))) {
            edit_mode = !edit_mode;
            if (!edit_mode) sim_preview = false;
        }
        ImGui::SameLine();
        ImGui::Checkbox(i18n.tr_cstr("ds_sim_preview", "Simula Telemetria (Test)"), &sim_preview);

        if (edit_mode) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(150.0f);
            ImGui::InputText("##TplName", tpl_name_buf, sizeof(tpl_name_buf));
            ImGui::SameLine();
            if (ImGui::Button(i18n.tr_cstr("ds_save_tpl", "Salva Template"))) {
                tpl.name = tpl_name_buf;
                if (tpl.save_to_ini(dash_dir / (tpl.name + ".ini"))) {
                    status_msg = i18n.tr("ds_saved_ok", "Template dashboard salvato!");
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("GT3")) {
                tpl = osw::DashTemplate::make_default_gt3();
                std::snprintf(tpl_name_buf, sizeof(tpl_name_buf), "%s", tpl.name.c_str());
                selected_idx = 0;
            }
            ImGui::SameLine();
            if (ImGui::Button("F1 OLED")) {
                tpl = osw::DashTemplate::make_default_formula();
                std::snprintf(tpl_name_buf, sizeof(tpl_name_buf), "%s", tpl.name.c_str());
                selected_idx = 0;
            }
            ImGui::SameLine();
            if (ImGui::Button(i18n.tr_cstr("ds_new_tpl", "Vuota"))) {
                tpl.widgets.clear();
                selected_idx = -1;
            }
        }

        ImGui::Separator();

        const float side_w = edit_mode ? 300.0f : 0.0f;
        const float canvas_area_w = ImGui::GetContentRegionAvail().x - side_w - (edit_mode ? 10.0f : 0.0f);

        ImGui::BeginChild("##DashCanvas", ImVec2(canvas_area_w, 0), true);
        const ImVec2 canvas_origin = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();

        if (edit_mode) {
            for (float gx = 0.0f; gx < canvas_area_w; gx += 20.0f) {
                dl->AddLine(ImVec2(canvas_origin.x + gx, canvas_origin.y),
                            ImVec2(canvas_origin.x + gx, canvas_origin.y + 600.0f),
                            IM_COL32(40, 55, 80, 55));
            }
            for (float gy = 0.0f; gy < 600.0f; gy += 20.0f) {
                dl->AddLine(ImVec2(canvas_origin.x, canvas_origin.y + gy),
                            ImVec2(canvas_origin.x + canvas_area_w, canvas_origin.y + gy),
                            IM_COL32(40, 55, 80, 55));
            }
        }

        if (edit_mode && ImGui::IsWindowHovered()) {
            const ImVec2 mp = ImGui::GetMousePos();
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                dragging_idx = -1;
                resizing = false;
                for (int i = static_cast<int>(tpl.widgets.size()) - 1; i >= 0; --i) {
                    const auto& w = tpl.widgets[static_cast<std::size_t>(i)];
                    const ImVec2 p0(canvas_origin.x + w.x, canvas_origin.y + w.y);
                    const ImVec2 p1(p0.x + w.w, p0.y + w.h);
                    if (mp.x >= p0.x && mp.x <= p1.x && mp.y >= p0.y && mp.y <= p1.y) {
                        selected_idx = i;
                        dragging_idx = i;
                        if (mp.x >= p1.x - 18.0f && mp.y >= p1.y - 18.0f) {
                            resizing = true;
                        } else {
                            drag_offset = ImVec2(mp.x - p0.x, mp.y - p0.y);
                        }
                        break;
                    }
                }
            }
            if (dragging_idx >= 0 && dragging_idx < static_cast<int>(tpl.widgets.size())) {
                if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                    auto& w = tpl.widgets[static_cast<std::size_t>(dragging_idx)];
                    if (resizing) {
                        w.w = std::max(50.0f, std::round((mp.x - (canvas_origin.x + w.x)) / 5.0f) * 5.0f);
                        w.h = std::max(30.0f, std::round((mp.y - (canvas_origin.y + w.y)) / 5.0f) * 5.0f);
                    } else {
                        w.x = std::max(0.0f, std::round((mp.x - canvas_origin.x - drag_offset.x) / 5.0f) * 5.0f);
                        w.y = std::max(0.0f, std::round((mp.y - canvas_origin.y - drag_offset.y) / 5.0f) * 5.0f);
                    }
                }
            }
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                dragging_idx = -1;
                resizing = false;
            }
        }

        for (int i = 0; i < static_cast<int>(tpl.widgets.size()); ++i) {
            draw_dash_widget(dl, canvas_origin, tpl.widgets[static_cast<std::size_t>(i)],
                             state, edit_mode && (i == selected_idx), edit_mode);
        }
        ImGui::EndChild();

        if (edit_mode) {
            ImGui::SameLine();
            ImGui::BeginChild("##DashInspector", ImVec2(side_w, 0), true);
            ImGui::TextColored(ImVec4(0.25f, 0.85f, 1.0f, 1.0f), "%s",
                i18n.tr_cstr("ds_add_widget", "Aggiungi Elemento"));
            static int new_type_idx = 0;
            const char* type_labels[] = {
                "RPM LED Bar", "Gear Indicator", "Speed (km/h)", "RPM Digital",
                "Fuel & Laps", "4 Tyres (Temp/PSI)", "Pedals (Thr/Brk)", "Lap Times", "TC / ABS / Bias"
            };
            ImGui::SetNextItemWidth(-1.0f);
            ImGui::Combo("##NewType", &new_type_idx, type_labels, 9);
            if (ImGui::Button("+ Add", ImVec2(-1.0f, 30.0f))) {
                osw::DashWidget nw{};
                nw.id = static_cast<int>(tpl.widgets.size()) + 1;
                nw.type = static_cast<osw::DashWidgetType>(new_type_idx);
                nw.label = type_labels[new_type_idx];
                nw.x = 40.0f;
                nw.y = 40.0f;
                tpl.widgets.push_back(nw);
                selected_idx = static_cast<int>(tpl.widgets.size()) - 1;
            }

            ImGui::Separator();
            ImGui::Text("%s:", i18n.tr_cstr("ds_load_tpl", "Carica Template"));
            if (fs::exists(dash_dir, ec) && fs::is_directory(dash_dir, ec))
            for (const auto& entry : fs::directory_iterator(dash_dir, ec)) {
                if (entry.path().extension() == ".ini") {
                    const std::string stem = entry.path().stem().string();
                    if (ImGui::SmallButton(stem.c_str())) {
                        if (tpl.load_from_ini(entry.path())) {
                            std::snprintf(tpl_name_buf, sizeof(tpl_name_buf), "%s", tpl.name.c_str());
                            selected_idx = tpl.widgets.empty() ? -1 : 0;
                        }
                    }
                    ImGui::SameLine();
                }
            }
            ImGui::NewLine();
            ImGui::Separator();

            if (selected_idx >= 0 && selected_idx < static_cast<int>(tpl.widgets.size())) {
                auto& w = tpl.widgets[static_cast<std::size_t>(selected_idx)];
                ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.15f, 1.0f), "%s #%d",
                    i18n.tr_cstr("ds_props", "Proprietà"), w.id);

                char lbl_buf[64]{};
                std::snprintf(lbl_buf, sizeof(lbl_buf), "%s", w.label.c_str());
                if (ImGui::InputText(i18n.tr_cstr("ds_label", "Etichetta"), lbl_buf, sizeof(lbl_buf))) {
                    w.label = lbl_buf;
                }
                ImGui::DragFloat("X", &w.x, 5.0f, 0.0f, 1200.0f, "%.0f");
                ImGui::DragFloat("Y", &w.y, 5.0f, 0.0f, 800.0f, "%.0f");
                ImGui::DragFloat("W", &w.w, 5.0f, 40.0f, 1200.0f, "%.0f");
                ImGui::DragFloat("H", &w.h, 5.0f, 25.0f, 800.0f, "%.0f");
                ImGui::SliderFloat(i18n.tr_cstr("ds_scale", "Scala"), &w.font_scale, 0.6f, 4.0f, "%.2f");

                ImVec4 c = ImGui::ColorConvertU32ToFloat4(w.accent_rgba);
                if (ImGui::ColorEdit3("Accent", &c.x)) {
                    w.accent_rgba = ImGui::ColorConvertFloat4ToU32(c);
                }

                ImGui::Spacing();
                if (ImGui::Button(i18n.tr_cstr("ds_del_widget", "Elimina Elemento"), ImVec2(-1.0f, 28.0f))) {
                    tpl.widgets.erase(tpl.widgets.begin() + selected_idx);
                    selected_idx = tpl.widgets.empty() ? -1 : 0;
                }
            }

            if (!status_msg.empty()) {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.3f, 0.95f, 0.5f, 1.0f), "%s", status_msg.c_str());
            }
            ImGui::EndChild();
        }

        ImGui::End();

        ImGui::Render();
        int display_w = 0, display_h = 0;
        glfwGetFramebufferSize(win, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.03f, 0.04f, 0.06f, 1.0f);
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
