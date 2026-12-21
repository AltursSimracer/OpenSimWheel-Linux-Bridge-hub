#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#pragma comment(lib, "Ole32.lib")
#endif

#include <sstream>
#include <thread>
#include <mutex>
#include <atomic>
#include <fstream>
#include "osw/cockpit_theme.hpp"
#include "osw/dash_state.hpp"
#include "osw/hub_engine.hpp"
#include "osw/daemon_client.hpp"
#include "osw/proton_satellites.hpp"
#include "osw/i18n.hpp"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

[[nodiscard]] fs::path get_user_data_dir() {
    std::error_code ec;
#ifdef _WIN32
    PWSTR path_tmp = nullptr;
    if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path_tmp)) && path_tmp) {
        fs::path p(path_tmp);
        ::CoTaskMemFree(path_tmp);
        p /= L"OpenSimWheel";
        fs::create_directories(p, ec);
        return p;
    }
#endif
    const char* home = std::getenv("HOME");
    fs::path p = home ? fs::path(home) / ".config" / "opensimwheel" : fs::current_path();
    fs::create_directories(p, ec);
    return p;
}

void report_fatal_startup_error(const std::string& msg) {
    const fs::path log_path = get_user_data_dir() / "osw_startup_error.log";
    std::ofstream log(log_path, std::ios::app);
    if (log.is_open()) {
        log << msg << "\n";
    }
#ifdef _WIN32
    ::MessageBoxA(nullptr, msg.c_str(), "OpenSimWheel HUB 2 - Errore Avvio", MB_OK | MB_ICONERROR);
#else
    std::fprintf(stderr, "[OpenSimWheel HUB 2] %s\n", msg.c_str());
#endif
}

[[nodiscard]] fs::path get_executable_path(const char* argv0) {
    std::error_code ec;
#ifdef _WIN32
    wchar_t wbuf[MAX_PATH]{};
    const DWORD len = ::GetModuleFileNameW(nullptr, wbuf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return fs::weakly_canonical(fs::path(wbuf), ec);
    }
#endif
    return fs::weakly_canonical(argv0 ? argv0 : ".", ec);
}

[[nodiscard]] fs::path resolve_resource_dir(const fs::path& exe_path) {
    std::error_code ec;
    fs::path dir = exe_path.has_parent_path() ? exe_path.parent_path() : fs::current_path();
    for (int i = 0; i < 4; ++i) {
        if (fs::exists(dir / "lang", ec)) return dir;
        if (dir.has_parent_path() && dir != dir.parent_path()) dir = dir.parent_path();
        else break;
    }
    return exe_path.has_parent_path() ? exe_path.parent_path() : fs::current_path();
}

void launch_detached_tool(const fs::path& exe_dir, const std::string& bin_name) {
    std::error_code ec;
#ifdef _WIN32
    const fs::path target = exe_dir / (bin_name + ".exe");
    if (!fs::exists(target, ec) || !fs::is_regular_file(target, ec)) return;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring app = target.wstring();
    if (::CreateProcessW(app.c_str(), nullptr, nullptr, nullptr, FALSE,
                         CREATE_NEW_PROCESS_GROUP,
                         nullptr, exe_dir.c_str(), &si, &pi)) {
        ::CloseHandle(pi.hThread);
        ::CloseHandle(pi.hProcess);
    }
#else
    const fs::path target = exe_dir / bin_name;
    if (fs::exists(target, ec)) {
        const std::string cmd = "nohup \"" + target.string() + "\" >/dev/null 2>&1 &";
        const int rc = std::system(cmd.c_str());
        (void)rc;
    }
#endif
}

std::string detect_lan_ip() {
#ifdef _WIN32
    char host[256]{};
    if (::gethostname(host, sizeof(host)) == 0) {
        addrinfo hints{};
        hints.ai_family = AF_INET;
        addrinfo* res = nullptr;
        if (::getaddrinfo(host, nullptr, &hints, &res) == 0 && res) {
            for (addrinfo* p = res; p != nullptr; p = p->ai_next) {
                auto* sin = reinterpret_cast<sockaddr_in*>(p->ai_addr);
                char ipStr[INET_ADDRSTRLEN]{};
                if (::inet_ntop(AF_INET, &sin->sin_addr, ipStr, sizeof(ipStr))) {
                    std::string ip(ipStr);
                    if (ip != "127.0.0.1" && ip.rfind("169.254.", 0) != 0) {
                        ::freeaddrinfo(res);
                        return ip;
                    }
                }
            }
            ::freeaddrinfo(res);
        }
    }
    return "127.0.0.1";
#else
    FILE* fp = popen("hostname -I 2>/dev/null | awk '{print $1}'", "r");
    if (!fp) return "127.0.0.1";
    char buf[64]{};
    if (fgets(buf, sizeof(buf), fp)) {
        pclose(fp);
        std::string s(buf);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
        if (!s.empty()) return s;
    } else {
        pclose(fp);
    }
    return "127.0.0.1";
#endif
}
void draw_hub_rpm_bar(int rpm, int max_rpm) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 28.0f;

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(12, 18, 28, 255), 6.0f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), IM_COL32(55, 85, 120, 140), 6.0f);

    const float ratio = (max_rpm > 0)
        ? std::clamp(static_cast<float>(rpm) / static_cast<float>(max_rpm), 0.0f, 1.0f)
        : 0.0f;

    constexpr int n_leds = 15;
    const float pad = 10.0f;
    const float step = (w - pad * 2.0f) / static_cast<float>(n_leds);
    const float rad = std::min(9.5f, step * 0.36f);

    for (int i = 0; i < n_leds; ++i) {
        const float thr = 0.42f + (static_cast<float>(i) / static_cast<float>(n_leds)) * 0.55f;
        const bool on = (ratio >= thr);
        ImU32 col = IM_COL32(30, 40, 56, 255);
        if (on) {
            if (i < 5) col = IM_COL32(34, 225, 95, 255);
            else if (i < 10) col = IM_COL32(250, 204, 21, 255);
            else col = IM_COL32(239, 68, 68, 255);
        }
        dl->AddCircleFilled(ImVec2(p.x + pad + step * (static_cast<float>(i) + 0.5f), p.y + h * 0.5f), rad, col, 16);
    }

    ImGui::Dummy(ImVec2(w, h + 4.0f));
}

void open_external_url(const char* url) {
    if (!url) return;
    const std::string u(url);
    if (u.rfind("https://", 0) != 0 && u.rfind("http://127.0.0.1:", 0) != 0) return;
#ifdef _WIN32
    ::ShellExecuteA(nullptr, "open", u.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    std::string safe_url(url);
    std::string cmd = "setsid -f xdg-open '" + safe_url + "' >/dev/null 2>&1 || gio open '" + safe_url + "' >/dev/null 2>&1 &";
    const int rc = std::system(cmd.c_str());
    (void)rc;
#endif
}

constexpr const char* OSW_CURRENT_VERSION = "2.0.0";
constexpr const char* OSW_RELEASES_URL = "https://github.com";
constexpr const char* OSW_LATEST_API_URL = "https://github.com";

struct UpdateState {
    std::atomic<bool> checked{false};
    std::atomic<bool> available{false};
    std::atomic<bool> dismissed{false};
    std::mutex mtx;
    std::string latest_tag;
};

std::vector<int> parse_semver(const std::string& s) {
    std::string clean;
    for (char c : s) {
        if ((c >= '0' && c <= '9') || c == '.') clean.push_back(c);
        else if (!clean.empty()) break;
    }
    std::vector<int> parts;
    std::stringstream ss(clean);
    std::string item;
    while (std::getline(ss, item, '.')) {
        if (!item.empty()) parts.push_back(std::stoi(item));
    }
    while (parts.size() < 3) parts.push_back(0);
    return parts;
}

bool is_newer_version(const std::string& remote_tag, const std::string& local_ver) {
    const auto r = parse_semver(remote_tag);
    const auto l = parse_semver(local_ver);
    for (std::size_t i = 0; i < 3; ++i) {
        if (r[i] > l[i]) return true;
        if (r[i] < l[i]) return false;
    }
    return false;
}

void check_github_update_async(UpdateState& state) {
#ifdef _WIN32
    state.checked.store(true);
    return;
#endif
#ifdef _WIN32
    state.checked.store(true);
    return;
#endif
    std::thread([&state]() {
#ifdef _WIN32
        std::string cmd = std::string("curl.exe -fsSL --max-time 4 -H \"User-Agent: OpenSimWheel-HUB\" \"") + OSW_LATEST_API_URL + "\" 2>NUL";
        FILE* pipe = _popen(cmd.c_str(), "r");
#else
        std::string cmd = std::string("curl -fsSL --max-time 4 -H 'User-Agent: OpenSimWheel-HUB' '") + OSW_LATEST_API_URL + "' 2>/dev/null";
        FILE* pipe = popen(cmd.c_str(), "r");
#endif
        if (!pipe) {
            state.checked.store(true);
            return;
        }
        std::string json;
        std::array<char, 512> buf{};
        while (std::fgets(buf.data(), static_cast<int>(buf.size()), pipe) != nullptr) {
            json += buf.data();
        }
#ifdef _WIN32
        _pclose(pipe);
#else
        pclose(pipe);
#endif
        const std::string key = "\"tag_name\"";
        const auto kpos = json.find(key);
        if (kpos != std::string::npos) {
            const auto colon = json.find(':', kpos + key.size());
            const auto q1 = json.find('"', colon + 1);
            const auto q2 = (q1 != std::string::npos) ? json.find('"', q1 + 1) : std::string::npos;
            if (q1 != std::string::npos && q2 != std::string::npos && q2 > q1 + 1) {
                std::string tag = json.substr(q1 + 1, q2 - q1 - 1);
                if (is_newer_version(tag, OSW_CURRENT_VERSION)) {
                    std::lock_guard<std::mutex> lk(state.mtx);
                    state.latest_tag = tag;
                    state.available.store(true);
                }
            }
        }
        state.checked.store(true);
    }).detach();
}

} // namespace
int main(int argc, char** argv) {
    const fs::path exe_path = get_executable_path(argc > 0 ? argv[0] : nullptr);
    const fs::path exe_dir = exe_path.has_parent_path() ? exe_path.parent_path() : fs::current_path();
    const fs::path res_dir = resolve_resource_dir(exe_path);
    const fs::path user_dir = get_user_data_dir();

    osw::DaemonClient daemon_cli;
    osw::RemoteDaemonStatus daemon_st = daemon_cli.query("STATUS");
    osw::HubEngine engine(user_dir);
    (void)engine.initialize();
    bool auto_start_engine = engine.main_config().get_bool("HUB_SETTINGS", "auto_start_engine", false);
    if (auto_start_engine && !daemon_st.connected) {
        if (daemon_st.connected) { daemon_st = daemon_cli.query("START"); } else { (void)engine.start(); }
    }

    osw::I18nManager i18n;
    i18n.scan_directory(res_dir / "lang");
    (void)i18n.set_language(engine.runtime_config().lingua);

    char ip_nic_buf[64]{};
    char ip_disp_buf[64]{};
    std::snprintf(ip_nic_buf, sizeof(ip_nic_buf), "%s", engine.runtime_config().ip_nic.c_str());
    std::snprintf(ip_disp_buf, sizeof(ip_disp_buf), "%s", engine.runtime_config().ip_display.c_str());
    int port_disp = static_cast<int>(engine.runtime_config().porta_disp);
    int port_sim  = static_cast<int>(engine.runtime_config().porta_gioco);

    const std::array<const char*, 4> out_modes{
        "Auto / All (UDP + USB + Web)",
        "USB HID Only (Volante / LED)",
        "UDP Wi-Fi Only (Display / DDU)",
        "Web Dashboard Only (HTTP 8080)"
    };
    int out_mode_idx = 0;
    for (int i = 0; i < 4; ++i) {
        if (engine.runtime_config().output_mode == out_modes[static_cast<std::size_t>(i)]) {
            out_mode_idx = i;
            break;
        }
    }

    const auto& sims = engine.available_sims();
    int sim_idx = 0;
    for (std::size_t i = 0; i < sims.size(); ++i) {
        if (sims[i] == engine.runtime_config().sim_selezionato) {
            sim_idx = static_cast<int>(i);
            break;
        }
    }

    #ifndef _WIN32
    osw::theme::prepare_centered_glfw();
#endif
    if (!glfwInit()) {
        const char* desc = nullptr;
        glfwGetError(&desc);
        report_fatal_startup_error(std::string("glfwInit() fallito: ") + (desc ? desc : "errore sconosciuto"));
        return 1;
    }

    const char* glsl_version = "#version 330";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

#ifdef GLFW_X11_CLASS_NAME
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "opensimwheel-hub");
#endif
#ifdef GLFW_WAYLAND_APP_ID
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "opensimwheel-hub");
#endif

    GLFWwindow* win = glfwCreateWindow(1220, 910, "OpenSimWheel HUB 2 - Pit-Wall Telemetry Router", nullptr, nullptr);

    if (!win) {
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
        glsl_version = "#version 120";
        win = glfwCreateWindow(1220, 910, "OpenSimWheel HUB 2 - Pit-Wall Telemetry Router", nullptr, nullptr);
    }
    if (!win) {
        glfwDefaultWindowHints();
        glsl_version = "#version 110";
        win = glfwCreateWindow(1220, 910, "OpenSimWheel HUB 2 - Pit-Wall Telemetry Router", nullptr, nullptr);
    }

    if (!win) {
        const char* desc = nullptr;
        glfwGetError(&desc);
        report_fatal_startup_error(
            std::string("Impossibile creare la finestra OpenGL (glfwCreateWindow fallito): ") +
            (desc ? desc : "Driver video/OpenGL non supportato")
        );
        glfwTerminate();
        return 1;
    }

    osw::theme::center_window(win, 1220, 910);
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    osw::theme::load_crisp_font(19.5f);
    osw::theme::apply_cockpit_3d();

    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init(glsl_version);

    double last_pulse = 0.0;
    std::vector<osw::SatelliteStatus> sat_list = osw::ProtonSatelliteManager::scan_all();
    #ifndef _WIN32
    bool open_shm_modal = (engine.shm_guard().consent() == osw::ShmConsent::Unset);
#else
    bool open_shm_modal = false;
#endif
    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();
        const double now = glfwGetTime();

        if ((now - last_pulse) >= 0.08) {
            daemon_st = daemon_cli.query("STATUS");
        }
        if (!daemon_st.connected && !engine.is_running() && (now - last_pulse) >= 0.08) {
            last_pulse = now;
            engine.pulse_idle_wheel_link();
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("##OswHub2Main", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

        osw::theme::draw_cockpit_banner(
            i18n.tr_cstr("hub_title", "OPENSIMWHEEL HUB 2 - TELEMETRY & PIT-WALL ROUTER"),
            engine.is_running() ? engine.active_sim().c_str() : "STANDBY / READY",
            engine.is_running()
        );

        static UpdateState update_state;
        static bool update_check_started = false;
        if (!update_check_started) {
            update_check_started = true;
            check_github_update_async(update_state);
        }
        if (update_state.available.load() && !update_state.dismissed.load()) {
            std::string latest_ver;
            {
                std::lock_guard<std::mutex> lk(update_state.mtx);
                latest_ver = update_state.latest_tag;
            }
            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.10f, 0.34f, 0.18f, 0.95f));
            ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.25f, 0.85f, 0.45f, 1.0f));
            ImGui::BeginChild("##UpdateBanner", ImVec2(0.0f, 36.0f), true, ImGuiWindowFlags_NoScrollbar);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ImVec4(0.45f, 1.00f, 0.60f, 1.0f),
                "  NUOVA RELEASE DISPONIBILE: %s  (Versione installata: v%s)",
                latest_ver.c_str(), OSW_CURRENT_VERSION);

            const float ban_right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
            const float pad_x = ImGui::GetStyle().FramePadding.x * 2.0f;
            const float sp_x = ImGui::GetStyle().ItemSpacing.x;
            const float w_dl = ImGui::CalcTextSize("Scarica Aggiornamento").x + pad_x;
            const float w_cl = ImGui::CalcTextSize("Ignora").x + pad_x;
            ImGui::SameLine(ban_right - (w_dl + w_cl + sp_x));

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.65f, 0.32f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.78f, 0.40f, 1.0f));
            if (ImGui::SmallButton("Scarica Aggiornamento##OpenReleases")) {
                open_external_url(OSW_RELEASES_URL);
            }
            ImGui::PopStyleColor(2);

            ImGui::SameLine();
            if (ImGui::SmallButton("Ignora##DismissUpdate")) {
                update_state.dismissed.store(true);
            }
            ImGui::EndChild();
            ImGui::PopStyleColor(2);
        }

        ImGui::SetNextItemWidth(190.0f);
        if (ImGui::BeginCombo(i18n.tr_cstr("language", "Lingua"), i18n.current_code().c_str())) {
            for (const auto& l : i18n.languages()) {
                if (ImGui::Selectable(l.name.c_str(), l.code == i18n.current_code())) {
                    i18n.set_language(l.code);
                    engine.runtime_config().lingua = l.code;
                    engine.main_config().set("SETTINGS", "language", l.code);
                    (void)engine.main_config().save(engine.main_config_path().string());
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.30f, 0.90f, 0.65f, 1.0f), "  |  %s: http://%s:%u",
            i18n.tr_cstr("hub_web_url", "Web Live Dash"),
            ip_nic_buf,
            static_cast<unsigned>(engine.web_port()));
        const float right_edge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        const float pad_x = ImGui::GetStyle().FramePadding.x * 2.0f;
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float total_btns_w =
            (ImGui::CalcTextSize("Ko-fi").x + pad_x) +
            (ImGui::CalcTextSize("PayPal").x + pad_x) +
            (ImGui::CalcTextSize(i18n.tr_cstr("hub_btn_open_web", "Apri Web Dash")).x + pad_x) +
            (spacing * 2.0f);
        ImGui::SameLine(right_edge - total_btns_w);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.95f, 0.35f, 0.34f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.00f, 0.45f, 0.44f, 1.0f));
        if (ImGui::SmallButton("Ko-fi##SupportKofi")) {
            open_external_url("https://ko-fi.com");
        }
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Supporta il progetto su Ko-fi (https://ko-fi.com)");

        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.00f, 0.27f, 0.49f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.00f, 0.38f, 0.68f, 1.0f));
        if (ImGui::SmallButton("PayPal##SupportPayPal")) {
            open_external_url("https://paypal.me");
        }
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Dona con PayPal (https://paypal.me)");
        ImGui::SameLine();
        if (ImGui::SmallButton(i18n.tr_cstr("hub_btn_open_web", "Apri Web Dash"))) {
            const std::string url = "http://127.0.0.1:" + std::to_string(engine.web_port());
            open_external_url(url.c_str());
        }
#ifndef _WIN32
#ifndef _WIN32
        ImGui::SameLine();
        const int k_val = osw::KernelShmGuard::read_kernel_ptrace_scope();
        const bool k_open = (k_val == 0);
        ImGui::TextColored(k_open ? ImVec4(0.98f, 0.78f, 0.15f, 1.0f) : ImVec4(0.35f, 0.85f, 1.0f, 1.0f),
            "  |  %s: %s",
            i18n.tr_cstr("shm_badge_lbl", "Kernel SHM"),
            k_open ? i18n.tr_cstr("shm_state_open", "APERTO IN GARA (0)")
                   : i18n.tr_cstr("shm_state_locked", "PROTETTO (1)"));
        ImGui::SameLine();
        if (ImGui::SmallButton("?##ShmInfo")) {
            open_shm_modal = true;
        }

        if (open_shm_modal) {
            ImGui::OpenPopup(i18n.tr_cstr("shm_popup_title", "Autorizzazione Accesso Memoria Condivisa"));
            open_shm_modal = false;
        }
        ImGui::SetNextWindowSize(ImVec2(620.0f, 0.0f), ImGuiCond_Appearing);
        if (ImGui::BeginPopupModal(i18n.tr_cstr("shm_popup_title", "Autorizzazione Accesso Memoria Condivisa"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            ImGui::TextWrapped("%s", i18n.tr_cstr("shm_popup_body",
                "Per leggere telemetria avanzata direttamente dalla memoria di alcuni simulatori su Linux, il kernel richiede ptrace_scope = 0.\n\nViene aperto (0) SOLO mentre sia l'Hub sia il gioco sono aperti e torna subito a 1 alla chiusura."));
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            if (ImGui::Button(i18n.tr_cstr("shm_btn_allow", "Attiva Dinamico (0 in gara -> 1 alla chiusura)"), ImVec2(-1.0f, 32.0f))) {
                engine.shm_guard().set_consent(osw::ShmConsent::Allow, engine.main_config(), engine.main_config_path().string());
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::Button(i18n.tr_cstr("shm_btn_deny", "Non Attivare (Mantieni sempre 1)"), ImVec2(-1.0f, 30.0f))) {
                engine.shm_guard().set_consent(osw::ShmConsent::Deny, engine.main_config(), engine.main_config_path().string());
                ImGui::CloseCurrentPopup();
            }
            if (ImGui::Button(i18n.tr_cstr("shm_btn_later", "Decidi piu' tardi"), ImVec2(-1.0f, 28.0f))) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
#endif
#endif

        ImGui::Spacing();

        const float hub_avail_h = ImGui::GetContentRegionAvail().y;
        const float cfg_card_h = std::max(275.0f, hub_avail_h * 0.45f);
        const float tools_card_h = std::max(108.0f, hub_avail_h * 0.18f);
        ImGui::BeginChild("##HubConfigCard", ImVec2(0, cfg_card_h), true);
        const bool locked = engine.is_running();

        ImGui::Columns(2, nullptr, false);
        if (!sims.empty()) {
            if (ImGui::BeginCombo(i18n.tr_cstr("hub_sim", "Simulatore"), sims[static_cast<std::size_t>(sim_idx)].c_str())) {
                for (int i = 0; i < static_cast<int>(sims.size()); ++i) {
                    if (ImGui::Selectable(sims[static_cast<std::size_t>(i)].c_str(), i == sim_idx)) {
                        sim_idx = i;
                        engine.runtime_config().sim_selezionato = sims[static_cast<std::size_t>(sim_idx)];
                        engine.main_config().set("SIMULATORE", "ultimo_simulatore", engine.runtime_config().sim_selezionato);
                        (void)engine.main_config().save(engine.main_config_path().string());
                        if (engine.is_running()) {
                            if (daemon_st.connected) { daemon_st = daemon_cli.query("STOP"); } else { engine.stop(); }
                            if (daemon_st.connected) { daemon_st = daemon_cli.query("START"); } else { (void)engine.start(); }
                        }
                    }
                }
                ImGui::EndCombo();
            }
        }
        if (locked) ImGui::BeginDisabled();
        ImGui::Combo(i18n.tr_cstr("hub_out_mode", "Modalità Output"), &out_mode_idx, out_modes.data(), 4);
        ImGui::InputText(i18n.tr_cstr("hub_ip_nic", "IP NIC Locale"), ip_nic_buf, sizeof(ip_nic_buf));

        ImGui::NextColumn();
        ImGui::InputText(i18n.tr_cstr("hub_ip_disp", "IP Display UDP"), ip_disp_buf, sizeof(ip_disp_buf));
        ImGui::InputInt(i18n.tr_cstr("hub_port_disp", "Porta Display"), &port_disp);
        ImGui::InputInt(i18n.tr_cstr("hub_port_sim", "Porta Sim (0=Auto)"), &port_sim);
        ImGui::Columns(1);

        if (locked) ImGui::EndDisabled();


        if (ImGui::Checkbox(i18n.tr_cstr("hub_auto_start", "Avvia Motore Automaticamente all'apertura dell'Hub"), &auto_start_engine)) {
            engine.main_config().set("HUB_SETTINGS", "auto_start_engine", auto_start_engine ? "1" : "0");
            (void)engine.main_config().save(engine.main_config_path().string());
        }

        ImGui::Spacing();
        if (!engine.is_running()) {
            osw::theme::push_primary_button();
            if (ImGui::Button(i18n.tr_cstr("hub_btn_start", "AVVIA MOTORE TELEMETRIA (100Hz)"), ImVec2(-1.0f, 44.0f))) {
                auto& rc = engine.runtime_config();
                rc.ip_nic = ip_nic_buf;
                rc.ip_display = ip_disp_buf;
                rc.porta_disp = static_cast<uint16_t>(std::clamp(port_disp, 1024, 65535));
                rc.porta_gioco = static_cast<uint16_t>((port_sim > 0 ? std::clamp(port_sim, 1024, 65535) : 0));
                rc.output_mode = out_modes[static_cast<std::size_t>(out_mode_idx)];
                if (!sims.empty()) rc.sim_selezionato = sims[static_cast<std::size_t>(sim_idx)];

                auto& cfg = engine.main_config();
                cfg.set("HARDWARE", "nic_ip", rc.ip_nic);
                cfg.set("HARDWARE", "volante_ip", rc.ip_display);
                cfg.set("HARDWARE", "volante_porta_udp", std::to_string(rc.porta_disp));
                cfg.set("HARDWARE", "periferica", rc.output_mode);
                cfg.set("SIMULATORE", "ascolto_porta_udp", std::to_string(rc.porta_gioco));
                cfg.set("SIMULATORE", "ultimo_simulatore", rc.sim_selezionato);
                (void)cfg.save(engine.main_config_path().string());

                if (daemon_st.connected) { daemon_st = daemon_cli.query("START"); } else { (void)engine.start(); }
            }
            osw::theme::pop_primary_button();
        } else {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.16f, 0.18f, 1.0f));
            if (ImGui::Button(i18n.tr_cstr("hub_btn_stop", "FERMA MOTORE"), ImVec2(-1.0f, 38.0f))) {
                if (daemon_st.connected) { daemon_st = daemon_cli.query("STOP"); } else { engine.stop(); }
            }
            ImGui::PopStyleColor();
        }
        ImGui::EndChild();

        ImGui::Spacing();

        ImGui::BeginChild("##HubToolsCard", ImVec2(0, tools_card_h), true);
        ImGui::TextColored(ImVec4(0.25f, 0.85f, 1.0f, 1.0f), "%s",
            i18n.tr_cstr("hub_tools_sec", "TOOLS STANDALONE INDIPENDENTI"));
        ImGui::Separator();
        const float btn_w = (ImGui::GetContentRegionAvail().x - 16.0f) / 3.0f;
        if (ImGui::Button("Wheel & Pedal Tuner", ImVec2(btn_w, 34.0f))) {
            launch_detached_tool(exe_dir, "osw_wheel_tuner");
        }
        ImGui::SameLine();
        if (ImGui::Button("Dash Studio (Generator)", ImVec2(btn_w, 34.0f))) {
            launch_detached_tool(exe_dir, "osw_dash_studio");
        }
        ImGui::SameLine();
        if (ImGui::Button("Overlay HUD (In-Game)", ImVec2(-1.0f, 34.0f))) {
            launch_detached_tool(exe_dir, "osw_overlay_hud");
        }

        if (ImGui::Button("Timing & Laps", ImVec2(btn_w, 34.0f))) {
            launch_detached_tool(exe_dir, "osw_timing_tower");
        }
        ImGui::SameLine();
#ifndef _WIN32
        if (ImGui::Button("udev / hidraw", ImVec2(btn_w, 34.0f))) {
            launch_detached_tool(exe_dir, "osw_udev_manager");
        }
        ImGui::SameLine();
#endif
        if (ImGui::Button("LED Studio (RGB)", ImVec2(-1.0f, 34.0f))) {
            launch_detached_tool(exe_dir, "osw_led_studio");
        }
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.55f, 0.35f, 1.0f));
        if (ImGui::Button("Condividi Telemetria", ImVec2(-1.0f, 34.0f))) {
            ImGui::OpenPopup("##ShareTelemetryPopup");
        }
        ImGui::PopStyleColor();

        if (ImGui::BeginPopupModal("##ShareTelemetryPopup", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            static const std::string lan_ip = detect_lan_ip();
            const osw::DashState snap = engine.snapshot_state();
            char url_buf[128];
            std::snprintf(url_buf, sizeof(url_buf), "http://%s:8080", lan_ip.c_str());
            char live_buf[256];
            std::snprintf(live_buf, sizeof(live_buf), "[OpenSimWheel Live] Sim: %s | Gear: %s | %d km/h | %d RPM | Fuel: %.1fL | URL: %s",
                snap.sim.c_str(), snap.gear.c_str(), snap.speed, snap.rpm, snap.fuel, url_buf);

            ImGui::TextColored(ImVec4(0.25f, 0.90f, 0.55f, 1.0f), "CONDIVIDI TELEMETRIA LIVE");
            ImGui::Separator();
            ImGui::Text("Web Live Dash (Browser / Tablet / Telefono):");
            ImGui::InputText("##ShareUrl", url_buf, sizeof(url_buf), ImGuiInputTextFlags_ReadOnly);
            ImGui::SameLine();
            if (ImGui::Button("Copia Link")) { ImGui::SetClipboardText(url_buf); }

            ImGui::Spacing();
            ImGui::Text("Riepilogo Live (da incollare in chat / Discord):");
            ImGui::InputText("##ShareLive", live_buf, sizeof(live_buf), ImGuiInputTextFlags_ReadOnly);
            ImGui::SameLine();
            if (ImGui::Button("Copia Dati")) { ImGui::SetClipboardText(live_buf); }

            ImGui::Spacing();
            if (ImGui::Button("Chiudi", ImVec2(120, 30))) { ImGui::CloseCurrentPopup(); }
            ImGui::EndPopup();
        }
        ImGui::EndChild();

        ImGui::Spacing();

        const osw::DashState st = engine.snapshot_state();
        ImGui::BeginChild("##HubLiveCard", ImVec2(0, 0), true);
        ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.15f, 1.0f), "%s  |  SIM: %s  |  %s: %llu (%.1f Hz)",
            i18n.tr_cstr("hub_live_sec", "TELEMETRIA PIT-WALL IN TEMPO REALE"),
            st.sim.c_str(),
            i18n.tr_cstr("hub_packets", "Pacchetti"),
            static_cast<unsigned long long>(st.packets),
            st.hz);
        ImGui::Separator();

        draw_hub_rpm_bar(st.rpm, st.max_rpm);

        ImGui::Columns(3, nullptr, true);
        ImGui::Text("GEAR: %s", st.gear.c_str());
        ImGui::Text("SPEED: %d km/h", st.speed);
        ImGui::Text("RPM: %d / %d", st.rpm, st.max_rpm);

        ImGui::NextColumn();
        ImGui::Text("FUEL: %.1f L (%.1f laps)", st.fuel, st.fuel_laps);
        ImGui::Text("TC: %d  |  ABS: %d", st.tc, st.abs);
        ImGui::Text("BRAKE BIAS: %.1f%%", st.brake_bias);

        ImGui::NextColumn();
        ImGui::Text("FL: %.0fC (%.1f)  FR: %.0fC (%.1f)", st.tyre_fl, st.tyre_press[0], st.tyre_fr, st.tyre_press[1]);
        ImGui::Text("RL: %.0fC (%.1f)  RR: %.0fC (%.1f)", st.tyre_rl, st.tyre_press[2], st.tyre_rr, st.tyre_press[3]);
        ImGui::Text("ERS: %.0f%%  |  LAP: %d", st.ers, st.lap);
        ImGui::Columns(1);

        ImGui::EndChild();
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

    if (daemon_st.connected) { daemon_st = daemon_cli.query("STOP"); } else { engine.stop(); }
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
