#include "osw/cockpit_theme.hpp"
#include "osw/dash_state.hpp"
#include "osw/hub_http_client.hpp"
#include "osw/i18n.hpp"
#include "osw/ini_config.hpp"
#include "osw/session_timing.hpp"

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
#include <fstream>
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

[[nodiscard]] std::string fetch_http_path(uint16_t port, std::string_view path) {
#ifdef _WIN32
    (void)port; (void)path;
    return {};
#else
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return {};
    timeval tv{};
    tv.tv_sec = 0;
    tv.tv_usec = 20000;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return {};
    }
    std::string req = "GET " + std::string(path) + " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
    if (::send(fd, req.data(), req.size(), 0) <= 0) {
        ::close(fd);
        return {};
    }
    std::string resp;
    char buf[4096];
    ssize_t n = 0;
    while ((n = ::recv(fd, buf, sizeof(buf), 0)) > 0) {
        resp.append(buf, static_cast<std::size_t>(n));
        if (resp.size() > 65536) break;
    }
    ::close(fd);
    const auto pos = resp.find("\r\n\r\n");
    return (pos == std::string::npos) ? std::string{} : resp.substr(pos + 4);
#endif
}

[[nodiscard]] double json_num(std::string_view obj, std::string_view key, double def = 0.0) {
    const std::string pat = "\"" + std::string(key) + "\":";
    const auto pos = obj.find(pat);
    if (pos == std::string_view::npos) return def;
    std::size_t i = pos + pat.size();
    while (i < obj.size() && (obj[i] == ' ' || obj[i] == '"')) ++i;
    double v = def;
    if (auto [p, ec] = std::from_chars(obj.data() + i, obj.data() + obj.size(), v); ec == std::errc()) return v;
    return def;
}

[[nodiscard]] std::string json_str(std::string_view obj, std::string_view key, std::string_view def = "") {
    const std::string pat = "\"" + std::string(key) + "\":\"";
    const auto pos = obj.find(pat);
    if (pos == std::string_view::npos) return std::string(def);
    const std::size_t start = pos + pat.size();
    const auto end = obj.find('"', start);
    if (end == std::string_view::npos) return std::string(def);
    return std::string(obj.substr(start, end - start));
}

void parse_timing_pro_json(std::string_view js, osw::SessionTimingSummary& out) {
    out.sim = json_str(js, "sim", out.sim);
    out.track = json_str(js, "track", out.track);
    out.car = json_str(js, "car", out.car);
    out.best_lap_s = json_num(js, "best_lap", 0.0);
    out.best_s1_s = json_num(js, "best_s1", 0.0);
    out.best_s2_s = json_num(js, "best_s2", 0.0);
    out.best_s3_s = json_num(js, "best_s3", 0.0);
    out.theoretical_best_s = json_num(js, "theoretical_best", 0.0);
    out.avg_pace_s = json_num(js, "avg_pace", 0.0);
    out.consistency_pct = json_num(js, "consistency", 0.0);
    out.valid_laps_count = static_cast<int>(json_num(js, "valid_laps", 0.0));

    const auto arr_pos = js.find("\"laps\":[");
    if (arr_pos == std::string_view::npos) return;
    std::size_t cursor = arr_pos + 8;
    out.laps.clear();
    while (cursor < js.size()) {
        const auto b0 = js.find('{', cursor);
        if (b0 == std::string_view::npos) break;
        const auto b1 = js.find('}', b0);
        if (b1 == std::string_view::npos) break;
        const std::string_view item = js.substr(b0, b1 - b0 + 1);
        osw::CompletedLapRecord r{};
        r.lap_number = static_cast<int>(json_num(item, "lap", 0));
        r.lap_time_s = json_num(item, "time", 0.0);
        r.s1_s = json_num(item, "s1", 0.0);
        r.s2_s = json_num(item, "s2", 0.0);
        r.s3_s = json_num(item, "s3", 0.0);
        r.top_speed_kmh = static_cast<int>(json_num(item, "top_speed", 0));
        r.fuel_used_l = json_num(item, "fuel_used", 0.0);
        r.avg_tyre_temp_c = json_num(item, "tyre_avg", 0.0);
        r.valid = (item.find("\"valid\":true") != std::string_view::npos);
        out.laps.push_back(r);
        cursor = b1 + 1;
    }
}

void parse_standings_json(std::string_view js, std::vector<osw::StandingsEntry>& out) {
    const auto arr_pos = js.find("\"standings\":[");
    if (arr_pos == std::string_view::npos) return;
    std::size_t cursor = arr_pos + 13;
    out.clear();
    while (cursor < js.size()) {
        const auto b0 = js.find('{', cursor);
        if (b0 == std::string_view::npos) break;
        const auto b1 = js.find('}', b0);
        if (b1 == std::string_view::npos) break;
        const std::string_view item = js.substr(b0, b1 - b0 + 1);
        osw::StandingsEntry e{};
        e.pos = static_cast<int>(json_num(item, "pos", 1));
        e.driver = json_str(item, "driver", "Driver");
        e.car = json_str(item, "car", "GT3");
        e.lap = static_cast<int>(json_num(item, "lap", 1));
        e.best_lap = json_num(item, "best_lap", 0.0);
        e.last_lap = json_num(item, "last_lap", 0.0);
        out.push_back(std::move(e));
        cursor = b1 + 1;
    }
}

void build_simulated_session(osw::SessionTimingSummary& sum, std::vector<osw::StandingsEntry>& st) {
    sum.sim = "LMU / GT3";
    sum.track = "Autodromo Nazionale Monza";
    sum.car = "Ferrari 296 GT3";
    sum.laps = {
        {1, 108.412, 34.810, 38.120, 35.482, 274, 2.38, 79.4, true},
        {2, 107.654, 34.490, 37.880, 35.284, 276, 2.34, 82.1, true},
        {3, 107.218, 34.310, 37.750, 35.158, 277, 2.33, 83.5, true},
        {4, 108.905, 34.420, 38.910, 35.575, 275, 2.31, 84.0, false},
        {5, 107.089, 34.350, 37.612, 35.127, 278, 2.32, 84.2, true},
        {6, 107.145, 34.285, 37.690, 35.170, 278, 2.32, 84.5, true}
    };
    sum.best_lap_s = 107.089;
    sum.best_s1_s = 34.285;
    sum.best_s2_s = 37.612;
    sum.best_s3_s = 35.127;
    sum.theoretical_best_s = 34.285 + 37.612 + 35.127;
    sum.avg_pace_s = 107.503;
    sum.consistency_pct = 99.5;
    sum.valid_laps_count = 5;

    st = {
        {1, "A. Pier Guidi",   "Ferrari 296 GT3",      6, 106.942, 107.110},
        {2, "Alex (You)",      "Ferrari 296 GT3",      6, 107.089, 107.145},
        {3, "D. Vanthoor",     "BMW M4 GT3",           6, 107.190, 107.302},
        {4, "K. Estre",        "Porsche 911 GT3 R",    6, 107.255, 107.410},
        {5, "R. Marciello",    "BMW M4 GT3",           6, 107.310, 107.512},
        {6, "M. Bortolotti",   "Lamborghini Huracan",  6, 107.402, 107.620},
        {7, "J. Gounon",       "Mercedes-AMG GT3",     6, 107.488, 107.590},
        {8, "N. Thiim",        "Aston Martin Vantage", 6, 107.540, 107.780}
    };
}

} // namespace

int main(int argc, char** argv) {
    const fs::path root_dir = resolve_root_dir(argc > 0 ? argv[0] : nullptr);
    const fs::path cfg_path = osw::paths::user_data_dir() / "config.ini";
    const fs::path lang_dir = root_dir / "lang";
    const fs::path sess_dir = osw::paths::user_data_dir() / "sessions";
    std::error_code ec;
    fs::create_directories(sess_dir, ec);

    osw::IniConfig cfg;
    (void)cfg.load(cfg_path.string());

    osw::I18nManager i18n;
    i18n.scan_directory(lang_dir);
    (void)i18n.set_language(cfg.get("SETTINGS", "language", "it"));

    bool sim_mode = false;
    osw::SessionTimingSummary summary{};
    std::vector<osw::StandingsEntry> standings;
    std::string status_msg;
    double last_poll = -1.0;

    #ifndef _WIN32
    osw::theme::prepare_centered_glfw();
#endif
    if (!glfwInit()) return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    #ifdef GLFW_X11_CLASS_NAME
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "opensimwheel-timing-tower");
#endif
#ifdef GLFW_WAYLAND_APP_ID
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "opensimwheel-timing-tower");
#endif
    GLFWwindow* win = glfwCreateWindow(1260, 820, "OpenSimWheel - Live Timing Tower & Lap Analyzer", nullptr, nullptr);
    if (!win) { glfwTerminate(); return 1; }
    osw::theme::center_window(win, 1260, 820);
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    osw::theme::load_crisp_font(19.5f);
    osw::theme::apply_cockpit_3d();

    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();
        const double now = glfwGetTime();

        if (sim_mode) {
            build_simulated_session(summary, standings);
        } else if ((now - last_poll) >= 0.25) {
            last_poll = now;
            const std::string j_pro = fetch_http_path(8080, "/api/timing_pro");
            if (!j_pro.empty()) parse_timing_pro_json(j_pro, summary);
            const std::string j_tel = fetch_http_path(8080, "/api/telemetry");
            if (!j_tel.empty()) parse_standings_json(j_tel, standings);
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("##TimingTowerMain", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

        std::string sub = summary.sim.empty() ? "LIVE PIT-WALL TIMING" : (summary.sim + " | " + summary.track);
        osw::theme::draw_cockpit_banner(
            i18n.tr_cstr("tm_title", "OSW LIVE TIMING TOWER & LAP ANALYZER"),
            sub.c_str(),
            !summary.laps.empty() || !standings.empty()
        );

        ImGui::SetNextItemWidth(180.0f);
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
        ImGui::Checkbox(i18n.tr_cstr("tm_sim_test", "Simula Dati Sessione"), &sim_mode);
        ImGui::SameLine();
        if (ImGui::Button(i18n.tr_cstr("tm_export_csv", "Esporta Giri CSV"))) {
            const fs::path csv_out = sess_dir / "session_laps_export.csv";
            std::ofstream f(csv_out);
            if (f.is_open()) {
                f << "Lap,Time_s,Formatted,S1_s,S2_s,S3_s,TopSpeed_kmh,FuelUsed_L,AvgTyreTemp_C,Valid\n";
                char row[256];
                for (const auto& l : summary.laps) {
                    std::snprintf(row, sizeof(row), "%d,%.3f,%s,%.3f,%.3f,%.3f,%d,%.2f,%.1f,%d\n",
                        l.lap_number, l.lap_time_s, osw::SessionTimingEngine::format_lap_time(l.lap_time_s).c_str(),
                        l.s1_s, l.s2_s, l.s3_s, l.top_speed_kmh, l.fuel_used_l, l.avg_tyre_temp_c, l.valid ? 1 : 0);
                    f << row;
                }
                status_msg = i18n.tr("tm_exported_ok", "Sessione esportata in sessions/!");
            }
        }
        if (!status_msg.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.3f, 0.95f, 0.5f, 1.0f), "%s", status_msg.c_str());
        }

        ImGui::Spacing();

        // KPI CARDS SUPERIORI (Best Lap, Theoretical Best, Passo Medio, Consistenza, Best Settori)
        ImGui::BeginChild("##TimingKpiBar", ImVec2(0, 92), true);
        ImGui::Columns(5, nullptr, true);

        ImGui::TextColored(ImVec4(0.75f, 0.45f, 1.0f, 1.0f), "%s", i18n.tr_cstr("tm_best_lap", "Best Lap"));
        ImGui::Text("%s", osw::SessionTimingEngine::format_lap_time(summary.best_lap_s).c_str());
        ImGui::NextColumn();

        ImGui::TextColored(ImVec4(0.25f, 0.92f, 0.65f, 1.0f), "%s", i18n.tr_cstr("tm_theo_best", "Giro Ideale"));
        ImGui::Text("%s", osw::SessionTimingEngine::format_lap_time(summary.theoretical_best_s).c_str());
        ImGui::NextColumn();

        ImGui::TextColored(ImVec4(0.35f, 0.80f, 1.0f, 1.0f), "%s", i18n.tr_cstr("tm_avg_pace", "Passo Medio"));
        ImGui::Text("%s", osw::SessionTimingEngine::format_lap_time(summary.avg_pace_s).c_str());
        ImGui::NextColumn();

        ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.15f, 1.0f), "%s", i18n.tr_cstr("tm_consistency", "Consistenza"));
        ImGui::Text("%.1f %% (%d giri)", summary.consistency_pct, summary.valid_laps_count);
        ImGui::NextColumn();

        ImGui::TextColored(ImVec4(0.75f, 0.45f, 1.0f, 1.0f), "Best S1 / S2 / S3");
        ImGui::Text("%.2f | %.2f | %.2f", summary.best_s1_s, summary.best_s2_s, summary.best_s3_s);
        ImGui::Columns(1);
        ImGui::EndChild();

        ImGui::Spacing();

        if (ImGui::BeginTabBar("##TimingTabs")) {
            // TAB 1: LIVE TIMING TOWER (CLASSIFICA)
            if (ImGui::BeginTabItem(i18n.tr_cstr("tm_tab_tower", "Classifica Live (Timing Tower)"))) {
                ImGui::BeginChild("##TowerScroll", ImVec2(0, 0), true);
                if (ImGui::BeginTable("##StandingsTbl", 6, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("POS", ImGuiTableColumnFlags_WidthFixed, 65.0f);
                    ImGui::TableSetupColumn("DRIVER", ImGuiTableColumnFlags_WidthStretch, 1.4f);
                    ImGui::TableSetupColumn("CAR", ImGuiTableColumnFlags_WidthStretch, 1.3f);
                    ImGui::TableSetupColumn("LAP", ImGuiTableColumnFlags_WidthFixed, 70.0f);
                    ImGui::TableSetupColumn("BEST LAP", ImGuiTableColumnFlags_WidthFixed, 145.0f);
                    ImGui::TableSetupColumn("LAST / GAP", ImGuiTableColumnFlags_WidthFixed, 155.0f);
                    ImGui::TableHeadersRow();

                    double leader_best = standings.empty() ? 0.0 : standings.front().best_lap;
                    for (const auto& r : standings) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("P%d", r.pos);
                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextUnformatted(r.driver.c_str());
                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextUnformatted(r.car.c_str());
                        ImGui::TableSetColumnIndex(3);
                        ImGui::Text("%d", r.lap);
                        ImGui::TableSetColumnIndex(4);
                        if (r.pos == 1 && r.best_lap > 0.1) {
                            ImGui::TextColored(ImVec4(0.75f, 0.45f, 1.0f, 1.0f), "%s",
                                osw::SessionTimingEngine::format_lap_time(r.best_lap).c_str());
                        } else {
                            ImGui::TextUnformatted(osw::SessionTimingEngine::format_lap_time(r.best_lap).c_str());
                        }
                        ImGui::TableSetColumnIndex(5);
                        if (r.pos == 1 || leader_best <= 0.1 || r.best_lap <= 0.1) {
                            ImGui::TextUnformatted(osw::SessionTimingEngine::format_lap_time(r.last_lap).c_str());
                        } else {
                            ImGui::Text("+%.3fs", r.best_lap - leader_best);
                        }
                    }
                    ImGui::EndTable();
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }

            // TAB 2: STORICO GIRI & SETTORI (TELEMETRY)
            if (ImGui::BeginTabItem(i18n.tr_cstr("tm_tab_laps", "Storico Giri & Settori (Telemetry)"))) {
                ImGui::BeginChild("##LapsScroll", ImVec2(0, 0), true);
                if (ImGui::BeginTable("##LapsHistoryTbl", 9, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
                    ImGui::TableSetupColumn("LAP", ImGuiTableColumnFlags_WidthFixed, 60.0f);
                    ImGui::TableSetupColumn("TIME", ImGuiTableColumnFlags_WidthFixed, 135.0f);
                    ImGui::TableSetupColumn("S1", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                    ImGui::TableSetupColumn("S2", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                    ImGui::TableSetupColumn("S3", ImGuiTableColumnFlags_WidthFixed, 100.0f);
                    ImGui::TableSetupColumn("V-MAX", ImGuiTableColumnFlags_WidthFixed, 105.0f);
                    ImGui::TableSetupColumn("FUEL", ImGuiTableColumnFlags_WidthFixed, 95.0f);
                    ImGui::TableSetupColumn("TYRE C", ImGuiTableColumnFlags_WidthFixed, 95.0f);
                    ImGui::TableSetupColumn("STATUS", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                    ImGui::TableHeadersRow();

                    auto print_sector = [](double val, double best) {
                        if (val <= 0.1) {
                            ImGui::TextUnformatted("--.---");
                        } else if (best > 0.1 && std::abs(val - best) < 0.002) {
                            ImGui::TextColored(ImVec4(0.75f, 0.45f, 1.0f, 1.0f), "%.3f", val);
                        } else {
                            ImGui::Text("%.3f", val);
                        }
                    };

                    for (auto it = summary.laps.rbegin(); it != summary.laps.rend(); ++it) {
                        const auto& l = *it;
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("#%d", l.lap_number);

                        ImGui::TableSetColumnIndex(1);
                        const bool is_pb = l.valid && summary.best_lap_s > 0.1 && std::abs(l.lap_time_s - summary.best_lap_s) < 0.002;
                        if (!l.valid) {
                            ImGui::TextColored(ImVec4(0.95f, 0.35f, 0.35f, 1.0f), "%s",
                                osw::SessionTimingEngine::format_lap_time(l.lap_time_s).c_str());
                        } else if (is_pb) {
                            ImGui::TextColored(ImVec4(0.75f, 0.45f, 1.0f, 1.0f), "%s",
                                osw::SessionTimingEngine::format_lap_time(l.lap_time_s).c_str());
                        } else {
                            ImGui::TextColored(ImVec4(0.30f, 0.92f, 0.55f, 1.0f), "%s",
                                osw::SessionTimingEngine::format_lap_time(l.lap_time_s).c_str());
                        }

                        ImGui::TableSetColumnIndex(2); print_sector(l.s1_s, summary.best_s1_s);
                        ImGui::TableSetColumnIndex(3); print_sector(l.s2_s, summary.best_s2_s);
                        ImGui::TableSetColumnIndex(4); print_sector(l.s3_s, summary.best_s3_s);

                        ImGui::TableSetColumnIndex(5); ImGui::Text("%d km/h", l.top_speed_kmh);
                        ImGui::TableSetColumnIndex(6); ImGui::Text("%.2f L", l.fuel_used_l);
                        ImGui::TableSetColumnIndex(7); ImGui::Text("%.1f C", l.avg_tyre_temp_c);
                        ImGui::TableSetColumnIndex(8);
                        if (l.valid) {
                            ImGui::TextColored(ImVec4(0.30f, 0.92f, 0.55f, 1.0f), "VALID");
                        } else {
                            ImGui::TextColored(ImVec4(0.95f, 0.35f, 0.35f, 1.0f), "OFF-TRACK");
                        }
                    }
                    ImGui::EndTable();
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }

            ImGui::EndTabBar();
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
