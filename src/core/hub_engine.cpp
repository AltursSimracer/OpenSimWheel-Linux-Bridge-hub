#include "osw/user_paths.hpp"
#include "osw/hub_engine.hpp"
#include "osw/ac_ace_bridge.hpp"
#include "osw/acc_bridge.hpp"
#include "osw/console_bridge.hpp"
#include "osw/lmu_bridge.hpp"
#include "osw/net_scanner.hpp"
#include "osw/pmr_bridge.hpp"
#include "osw/rf2_bridge.hpp"
#include "osw/rrre_bridge.hpp"
#include "osw/udp_socket.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <ranges>
#include <span>

#ifdef _WIN32
#include <windows.h>
#include <tlhelp32.h>
#else
#include <fcntl.h>
#include <glob.h>
#include <linux/joystick.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace osw {

namespace {

[[nodiscard]] std::string expand_tilde(std::string_view p) {
    if (p.starts_with("~/")) {
        const char* home = std::getenv("HOME");
        if (home != nullptr) {
            return std::string(home) + std::string(p.substr(1));
        }
    }
    return std::string(p);
}

#ifndef _WIN32
[[nodiscard]] std::vector<std::string> expand_glob(std::string_view pattern) {
    std::vector<std::string> out;
    const std::string exp = expand_tilde(pattern);
    glob_t g{};
    if (::glob(exp.c_str(), GLOB_TILDE, nullptr, &g) == 0) {
        for (std::size_t i = 0; i < g.gl_pathc; ++i) {
            out.emplace_back(g.gl_pathv[i]);
        }
    }
    ::globfree(&g);
    return out;
}

void set_proton_stop_flag(bool stop) {
    const std::array<std::string_view, 6> patterns{
        "/run/media/*/*/SteamLibrary/steamapps/compatdata/*/pfx/drive_c/osw_shm",
        "/run/media/*/*/steamapps/compatdata/*/pfx/drive_c/osw_shm",
        "/mnt/*/SteamLibrary/steamapps/compatdata/*/pfx/drive_c/osw_shm",
        "/mnt/*/steamapps/compatdata/*/pfx/drive_c/osw_shm",
        "~/.local/share/Steam/steamapps/compatdata/*/pfx/drive_c/osw_shm",
        "~/.steam/root/steamapps/compatdata/*/pfx/drive_c/osw_shm"
    };
    for (std::string_view pat : patterns) {
        for (const auto& dir : expand_glob(pat)) {
            const fs::path flag = fs::path(dir) / "stop.flag";
            std::error_code ec;
            if (stop) {
                std::ofstream f(flag);
                if (f.is_open()) f << "1";
            } else if (fs::exists(flag, ec)) {
                fs::remove(flag, ec);
            }
        }
    }
}

bool avvia_sender_proton(std::string_view appid, std::string_view script_name) {
    const std::string id{appid};
    const std::string scr{script_name};
    const std::array<std::string, 6> patterns{
        "~/.local/share/Steam/steamapps/compatdata/" + id + "/pfx/drive_c/osw_shm/" + scr,
        "~/.steam/root/steamapps/compatdata/" + id + "/pfx/drive_c/osw_shm/" + scr,
        "/run/media/*/*/steamapps/compatdata/" + id + "/pfx/drive_c/osw_shm/" + scr,
        "/run/media/*/*/SteamLibrary/steamapps/compatdata/" + id + "/pfx/drive_c/osw_shm/" + scr,
        "/mnt/*/steamapps/compatdata/" + id + "/pfx/drive_c/osw_shm/" + scr,
        "/mnt/*/SteamLibrary/steamapps/compatdata/" + id + "/pfx/drive_c/osw_shm/" + scr
    };
    for (const auto& pat : patterns) {
        for (const auto& match : expand_glob(pat)) {
            std::error_code ec;
            if (fs::exists(match, ec)) {
                const std::string cmd = "nohup bash \"" + match + "\" >/dev/null 2>&1 &";
                const int rc = std::system(cmd.c_str());
                (void)rc;
                std::cout << "[OSW] Sender Proton C++20 avviato: " << match << std::endl;
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] std::string detect_running_sim() {
    const std::string det = rileva_gioco_attivo();
    if (det.starts_with("LMU"))  return "LMU";
    if (det.starts_with("ACC"))  return "ACC";
    if (det.starts_with("ACE"))  return "ACE";
    if (det.starts_with("AC "))  return "AC";
    if (det.starts_with("RRRE")) return "RRRE";
    if (det.starts_with("rF2"))  return "RF2";
    if (det.starts_with("PMR"))  return "PMR";
    return {};
}
#else
void set_proton_stop_flag(bool stop) {
    std::error_code ec;
    const fs::path dir{"C:\\osw_shm"};
    fs::create_directories(dir, ec);
    const fs::path flag = dir / "stop.flag";
    if (stop) {
        std::ofstream f(flag);
        if (f.is_open()) f << "1";
    } else if (fs::exists(flag, ec)) {
        fs::remove(flag, ec);
    }
}

bool avvia_sender_proton(std::string_view, std::string_view script_name) {
    std::string exe_name;
    if (script_name.find("lmu") != std::string_view::npos) exe_name = "lmu_shm_sender.exe";
    else if (script_name.find("acc") != std::string_view::npos) exe_name = "acc_shm_sender.exe";
    else if (script_name.find("ace") != std::string_view::npos) exe_name = "ac_shm_sender.exe";
    else if (script_name.find("ac_") != std::string_view::npos) exe_name = "ac_shm_sender.exe";
    else if (script_name.find("rrre") != std::string_view::npos) exe_name = "rrre_shm_sender.exe";
    else return false;

    std::error_code ec;
    wchar_t wmod[MAX_PATH]{};
    ::GetModuleFileNameW(nullptr, wmod, MAX_PATH);
    fs::path base = fs::path(wmod).parent_path();

    const std::array<fs::path, 3> candidates{
        base / "satellites" / exe_name,
        base.parent_path() / "satellites" / exe_name,
        fs::current_path() / "build-msvc" / "satellites" / exe_name
    };

    for (const auto& cand : candidates) {
        if (fs::exists(cand, ec)) {
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            std::wstring wexe = cand.wstring();
            std::wstring wcmd = L"\"" + wexe + L"\"";
            if (script_name.find("ace") != std::string_view::npos) wcmd += L" 9005";
            if (::CreateProcessW(wexe.c_str(), wcmd.data(), nullptr, nullptr, FALSE,
                                 CREATE_NO_WINDOW | DETACHED_PROCESS,
                                 nullptr, cand.parent_path().c_str(), &si, &pi)) {
                ::CloseHandle(pi.hThread);
                ::CloseHandle(pi.hProcess);
                std::cout << "[OSW WIN32] Satellite telemetria avviato: " << cand.string() << std::endl;
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] std::string detect_running_sim() {
    HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return {};
    PROCESSENTRY32 pe{};
    pe.dwSize = sizeof(PROCESSENTRY32);
    std::string found;
    if (::Process32First(snap, &pe)) {
        do {
            std::string exe(pe.szExeFile);
            if (exe.find("Le Mans Ultimate") != std::string::npos) { found = "LMU"; break; }
            if (exe.find("AC2-Win64-Shipping") != std::string::npos || exe.find("acc.exe") != std::string::npos) { found = "ACC"; break; }
            if (exe.find("AssettoCorsaEVO") != std::string::npos) { found = "ACE"; break; }
            if (exe == "acs.exe" || exe == "AssettoCorsa.exe") { found = "AC"; break; }
            if (exe.find("RRRE") != std::string::npos) { found = "RRRE"; break; }
            if (exe.find("rFactor2") != std::string::npos) { found = "RF2"; break; }
            if (exe.find("ProjectMotorRacing") != std::string::npos) { found = "PMR"; break; }
        } while (::Process32Next(snap, &pe));
    }
    ::CloseHandle(snap);
    return found;
}
#endif

[[nodiscard]] std::string parse_sim_code(std::string_view sel) {
    if (sel.starts_with("AUTO")) return "AUTO";
    if (sel.starts_with("LMU"))  return "LMU";
    if (sel.starts_with("ACC"))  return "ACC";
    if (sel.starts_with("ACE"))  return "ACE";
    if (sel.starts_with("AC"))   return "AC";
    if (sel.starts_with("RRRE")) return "RRRE";
    if (sel.starts_with("rF2"))  return "RF2";
    if (sel.starts_with("PMR"))  return "PMR";
    if (sel.starts_with("CONSOLE")) return "CONSOLE";
    return "AUTO";
}

} // namespace

HubEngine::HubEngine(fs::path root_dir)
    : root_dir_(std::move(root_dir)),
      cfg_path_(root_dir_ / "config.ini"),
      bridge_cfg_path_(root_dir_ / "osw_bridge.ini"),
      web_dir_(osw::paths::exe_resource_dir(root_dir_) / "web") {
    elenco_sim_ = {
        "AUTO (Auto-Detect Tutti i Sim)",
        "LMU (Le Mans Ultimate)",
        "ACC (Assetto Corsa Competizione)",
        "AC (Assetto Corsa)",
        "ACE (Assetto Corsa EVO)",
        "RRRE (RaceRoom)",
        "rF2 (rFactor 2)",
        "PMR (Project Motor Racing)",
        "CONSOLE (PS5 / Xbox: GT7 / F1 / Forza)"
    };
}

HubEngine::~HubEngine() {
    stop();
    if (web_server_) {
        web_server_->stop();
    }
}

bool HubEngine::initialize() {
    if (initialized_.load(std::memory_order_acquire)) return true;

    (void)cfg_.load(cfg_path_.string());
    shm_guard_.load_from_config(cfg_);
    (void)bridge_cfg_.load(bridge_cfg_path_.string());

    rcfg_.lingua = cfg_.get("SETTINGS", "language", "it");
    rcfg_.ip_nic = cfg_.get("HARDWARE", "nic_ip", "127.0.0.1");
    rcfg_.ip_display = cfg_.get("HARDWARE", "volante_ip", "");
    rcfg_.porta_gioco = static_cast<uint16_t>(cfg_.get_int("SIMULATORE", "ascolto_porta_udp", 0));
    rcfg_.porta_disp = static_cast<uint16_t>(cfg_.get_int("HARDWARE", "volante_porta_udp", 20777));
    rcfg_.output_mode = cfg_.get("HARDWARE", "periferica", "Auto / All (UDP + USB + Web)");
    rcfg_.sim_selezionato = cfg_.get("SIMULATORE", "ultimo_simulatore", elenco_sim_.front());

    const std::string ip_lan = rileva_ip_cablato();
    const std::string ip_wlan = rileva_ip_wifi();
    if (!ip_lan.empty()) rcfg_.ip_nic = ip_lan;
    else if (!ip_wlan.empty()) rcfg_.ip_nic = ip_wlan;
    else if (rcfg_.ip_nic.empty()) rcfg_.ip_nic = "127.0.0.1";

    if (rcfg_.ip_display == "127.0.0.1" || rcfg_.ip_display == "0.0.0.0" || rcfg_.ip_display == "192.168.1.100") {
        rcfg_.ip_display.clear();
    }
    if (rcfg_.ip_display.empty() && rcfg_.ip_nic.starts_with("192.168.")) {
        const auto dot = rcfg_.ip_nic.rfind('.');
        if (dot != std::string::npos) rcfg_.ip_display = rcfg_.ip_nic.substr(0, dot) + ".255";
    }

    mappa_lingue_.clear();
    for (const auto& sec : cfg_.sections()) {
        if (cfg_.has_option(sec, "lang_name")) {
            std::string k = sec;
            std::ranges::transform(k, k.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            mappa_lingue_[k] = cfg_.get(sec, "lang_name");
        }
    }
    if (mappa_lingue_.empty()) {
        mappa_lingue_ = {{"it", "IT - Italiano"}, {"en", "EN - English"}};
    }

    router_.configure(
        cfg_.get_bool("PROTOCOLLI", "f1_udp", true),
        cfg_.get_bool("PROTOCOLLI", "open_json_udp", true),
        static_cast<uint16_t>(cfg_.get_int("PROTOCOLLI", "open_json_port", 20778)),
        cfg_.get("PROTOCOLLI", "serial_port", cfg_.get("HARDWARE", "serial_port", "auto")),
        cfg_.get_int("PROTOCOLLI", "serial_baud", cfg_.get_int("HARDWARE", "serial_baud", 115200)),
        true,
        true
    );

    web_port_ = static_cast<uint16_t>(bridge_cfg_.get_int("HUB_SETTINGS", "porta_web_dashboard", 8080));
    web_server_ = std::make_unique<LiveDashServer>(dash_state_, dash_mtx_, web_dir_);
    for (uint16_t p_try = web_port_; p_try < web_port_ + 6; ++p_try) {
        if (web_server_->start(p_try)) {
            web_port_ = p_try;
            break;
        }
    }

    initialized_.store(true, std::memory_order_release);
    return true;
}

void HubEngine::pulse_idle_wheel_link() {
    DashState snap{};
    {
        std::lock_guard<std::mutex> lk(dash_mtx_);
        snap = dash_state_;
    }
    router_.maintain_wheel_link(snap, false);
}

std::string HubEngine::active_sim() const {
    std::lock_guard<std::mutex> lk(active_sim_mtx_);
    return active_sim_name_;
}

DashState HubEngine::snapshot_state() const {
    std::lock_guard<std::mutex> lk(dash_mtx_);
    return dash_state_;
}

bool HubEngine::start() {
    if (!initialized_.load(std::memory_order_acquire)) {
        if (!initialize()) return false;
    }
    if (running_.load(std::memory_order_acquire)) return true;

    {
        std::lock_guard<std::mutex> lk(active_sim_mtx_);
        active_sim_name_ = parse_sim_code(rcfg_.sim_selezionato);
    }

    running_.store(true, std::memory_order_release);
    rotary_thread_ = std::jthread([this](std::stop_token st) { rotary_worker(st); });
    telemetry_thread_ = std::jthread([this](std::stop_token st) { telemetry_worker(st); });
    return true;
}

void HubEngine::stop() {
    if (!running_.exchange(false, std::memory_order_acq_rel)) return;

    if (rotary_thread_.joinable()) {
        rotary_thread_.request_stop();
        rotary_thread_.join();
    }
    if (telemetry_thread_.joinable()) {
        telemetry_thread_.request_stop();
        telemetry_thread_.join();
    }
    shm_guard_.force_close();
    set_proton_stop_flag(true);
    router_.clear_pxn_gt_one_leds();
}

void HubEngine::rotary_worker(std::stop_token st) {
#ifndef _WIN32
    const int btn_tc_dec  = cfg_.get_int("CONTROLS", "btn_tc_dec", 28);
    const int btn_tc_inc  = cfg_.get_int("CONTROLS", "btn_tc_inc", 29);
    const int btn_bb_dec  = cfg_.get_int("CONTROLS", "btn_bb_dec", 30);
    const int btn_bb_inc  = cfg_.get_int("CONTROLS", "btn_bb_inc", 31);
    const int btn_drs     = cfg_.get_int("CONTROLS", "btn_drs", 4);
    const int btn_abs_dec = cfg_.get_int("CONTROLS", "btn_abs_dec", 36);
    const int btn_abs_inc = cfg_.get_int("CONTROLS", "btn_abs_inc", 37);
    const std::string js_glob = cfg_.get("CONTROLS", "wheel_js_glob", "/dev/input/by-id/usb-PXN_*-joystick");

    int manual_tc = 2;
    int manual_abs = 1;
    double manual_bb = 56.5;
    int manual_drs = 0;

    int js_fd = -1;
    while (!st.stop_requested() && running_.load(std::memory_order_acquire)) {
        if (js_fd < 0) {
            for (const auto& path : expand_glob(js_glob)) {
                js_fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
                if (js_fd >= 0) break;
            }
            if (js_fd < 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                continue;
            }
        }
        struct js_event ev{};
        while (::read(js_fd, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
            const auto type = static_cast<uint8_t>(ev.type & ~static_cast<uint8_t>(JS_EVENT_INIT));
            if (type == JS_EVENT_BUTTON && ev.value == 1) {
                const int b = static_cast<int>(ev.number);
                if (b != btn_tc_dec && b != btn_tc_inc && b != btn_bb_dec && b != btn_bb_inc &&
                    b != btn_abs_dec && b != btn_abs_inc && b != btn_drs) continue;

                const std::string cur_sim_rot = active_sim();
                std::lock_guard<std::mutex> lk(dash_mtx_);
                if (b == btn_tc_dec || b == btn_tc_inc) {
                    if (!dash_state_.pxn_manual_tc_on && dash_state_.tc > 0) manual_tc = dash_state_.tc;
                    manual_tc = (b == btn_tc_dec) ? std::max(0, manual_tc - 1) : std::min(12, manual_tc + 1);
                    dash_state_.pxn_manual_tc_on = true;
                    dash_state_.pxn_manual_tc = manual_tc;
                } else if (b == btn_bb_dec || b == btn_bb_inc) {
                    if (!dash_state_.pxn_manual_bb_on) {
                        if (dash_state_.brake_bias > 1.0) manual_bb = dash_state_.brake_bias;
                        else if (dash_state_.bias > 1.0) manual_bb = dash_state_.bias;
                    }
                    const double step = (b == btn_bb_dec) ? -0.5 : 0.5;
                    manual_bb = std::clamp(std::round((manual_bb + step) * 10.0) / 10.0, 45.0, 75.0);
                    dash_state_.pxn_manual_bb_on = true;
                    dash_state_.pxn_manual_bb = manual_bb;
                } else if (b == btn_abs_dec || b == btn_abs_inc) {
                    if (cur_sim_rot == "ACC") continue;
                    if (!dash_state_.pxn_manual_abs_on && dash_state_.abs > 0) manual_abs = dash_state_.abs;
                    manual_abs = (b == btn_abs_dec) ? std::max(0, manual_abs - 1) : std::min(12, manual_abs + 1);
                    dash_state_.pxn_manual_abs_on = true;
                    dash_state_.pxn_manual_abs = manual_abs;
                } else if (b == btn_drs) {
                    if (!dash_state_.pxn_manual_drs_on) manual_drs = (dash_state_.drs > 0 ? 1 : 0);
                    manual_drs = (manual_drs > 0) ? 0 : 1;
                    dash_state_.pxn_manual_drs_on = true;
                    dash_state_.pxn_manual_drs = manual_drs;
                }
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (js_fd >= 0) ::close(js_fd);
#else
    (void)st;
#endif
}

void HubEngine::telemetry_worker(std::stop_token st) {
    const std::string sim_mode = parse_sim_code(rcfg_.sim_selezionato);
    const bool want_usb = (rcfg_.output_mode.find("USB") != std::string::npos ||
                           rcfg_.output_mode.find("Auto") != std::string::npos);

    UdpSocket out_sock;
    (void)out_sock.bind("0.0.0.0", 0);

    UdpSocket sock_lmu, sock_ac, sock_ace, sock_rrre, sock_pmr, sock_acc, sock_acc_shm, sock_gt7, sock_f1c, sock_forza;
    (void)sock_acc_shm.bind("127.0.0.1", 9001); sock_acc_shm.set_non_blocking(true);
    constexpr uint16_t acc_port = 9000;
    (void)sock_lmu.bind("127.0.0.1", 9009); sock_lmu.set_non_blocking(true);
    (void)sock_ac.bind("127.0.0.1", 9003);  sock_ac.set_non_blocking(true);
    (void)sock_ace.bind("127.0.0.1", 9005); sock_ace.set_non_blocking(true);
    (void)sock_rrre.bind("127.0.0.1", 9007); sock_rrre.set_non_blocking(true);
    const uint16_t pmr_p = (rcfg_.porta_gioco == 0 || rcfg_.porta_gioco == 9001 || rcfg_.porta_gioco == 9003 ||
                            rcfg_.porta_gioco == 9005 || rcfg_.porta_gioco == 9007 || rcfg_.porta_gioco == 9009)
                           ? 7576 : rcfg_.porta_gioco;
    (void)sock_pmr.bind("0.0.0.0", pmr_p);  sock_pmr.set_non_blocking(true);
    if (!sock_acc.bind(rcfg_.ip_nic, 0)) (void)sock_acc.bind("0.0.0.0", 0);
    sock_acc.set_non_blocking(true);
    (void)sock_gt7.bind("0.0.0.0", 33740);   sock_gt7.set_non_blocking(true);
    (void)sock_f1c.bind("0.0.0.0", 20777);   sock_f1c.set_non_blocking(true);
    (void)sock_forza.bind("0.0.0.0", 5300);  sock_forza.set_non_blocking(true);

    LmuBridge lmu_bridge;
    AcAceBridge ac_ace_bridge;
    AccBridge acc_bridge;
    PmrBridge pmr_bridge;
    RrreBridge rrre_bridge;
    Rf2Bridge rf2_bridge;
    ConsoleBridge console_bridge;

    std::array<uint8_t, 4096> rx_buf{};
    auto last_idle_led = std::chrono::steady_clock::now();
    auto last_rx_any = std::chrono::steady_clock::now() - std::chrono::seconds(10);
    auto last_auto_scan = std::chrono::steady_clock::now() - std::chrono::seconds(5);
    std::string launched_proton_sim;

    while (!st.stop_requested() && running_.load(std::memory_order_acquire)) {
        const auto now_loop = std::chrono::steady_clock::now();
        if (want_usb && std::chrono::duration_cast<std::chrono::milliseconds>(now_loop - last_idle_led).count() >= 100) {
            last_idle_led = now_loop;
            DashState snap_idle{};
            { std::lock_guard<std::mutex> lk(dash_mtx_); snap_idle = dash_state_; }
            const std::string cur_game_chk = active_sim();
            const bool has_recent_rx = std::chrono::duration_cast<std::chrono::milliseconds>(now_loop - last_rx_any).count() < 600;
            const bool game_running = has_recent_rx || (!cur_game_chk.empty() && cur_game_chk != "AUTO" && !detect_running_sim().empty());
            shm_guard_.sync_state(running_.load(std::memory_order_acquire), game_running);
            router_.maintain_wheel_link(snap_idle, game_running);
        }

        if (std::chrono::duration_cast<std::chrono::milliseconds>(now_loop - last_auto_scan).count() >= 1000) {
            last_auto_scan = now_loop;
            std::string det = (sim_mode == "AUTO") ? detect_running_sim() : sim_mode;
            std::string prev_sim;
            {
                std::lock_guard<std::mutex> slk(active_sim_mtx_);
                prev_sim = active_sim_name_;
                if (!det.empty() && det != active_sim_name_) active_sim_name_ = det;
            }
            if (!det.empty() && (det != prev_sim || det != launched_proton_sim)) {
                if (det != prev_sim) {
                    std::lock_guard<std::mutex> lk(dash_mtx_);
                    dash_state_ = DashState{};
                    dash_state_.sim = det;
                }
                if (det != launched_proton_sim) {
                    shm_guard_.force_close();
    set_proton_stop_flag(true);
                    std::this_thread::sleep_for(std::chrono::milliseconds(150));
                    set_proton_stop_flag(false);
                    if (det == "LMU")       (void)avvia_sender_proton("2399420", "start_lmu_shm.sh");
                    else if (det == "ACC")  (void)avvia_sender_proton("805550",  "start_acc_shm.sh");
                    else if (det == "AC")   (void)avvia_sender_proton("244210",  "start_ac_shm.sh");
                    else if (det == "ACE")  (void)avvia_sender_proton("3058630", "start_ace_shm.sh");
                    else if (det == "RRRE") (void)avvia_sender_proton("211500",  "start_rrre_shm.sh");
                    launched_proton_sim = det;
                }
            }
        }

        const std::string cur_auto = active_sim();

        if (cur_auto == "RF2" || cur_auto == "LMU") {
            rf2_bridge.tick(out_sock, rcfg_.ip_display, rcfg_.porta_disp, dash_state_, dash_mtx_, router_);
        }
        if (cur_auto == "ACC") {
            const double now_hs = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
            if ((acc_bridge.conn_id() < 0 || (now_hs - acc_bridge.last_rx_ts()) > 3.0) &&
                (now_hs - acc_bridge.last_hs_ts()) > 2.0) {
                acc_bridge.send_handshake(sock_acc, acc_port, rcfg_.ip_nic);
                acc_bridge.set_last_hs_ts(now_hs);
            }
        }

        bool got_any = false;
        int n = 0;
        while ((n = sock_lmu.recv_from(rx_buf.data(), rx_buf.size())) > 0) {
            got_any = true;
            lmu_bridge.process_packet(rx_buf.data(), static_cast<std::size_t>(n), out_sock, rcfg_.ip_display, rcfg_.porta_disp, dash_state_, dash_mtx_, router_);
        }
        while ((n = sock_acc_shm.recv_from(rx_buf.data(), rx_buf.size())) > 0) {
            got_any = true;
            acc_bridge.process_packet(rx_buf.data(), static_cast<std::size_t>(n), out_sock, rcfg_.ip_display, rcfg_.porta_disp, dash_state_, dash_mtx_, router_);
        }
        while ((n = sock_acc.recv_from(rx_buf.data(), rx_buf.size())) > 0) {
            got_any = true;
            acc_bridge.process_packet(rx_buf.data(), static_cast<std::size_t>(n), out_sock, rcfg_.ip_display, rcfg_.porta_disp, dash_state_, dash_mtx_, router_);
        }
        while ((n = sock_ac.recv_from(rx_buf.data(), rx_buf.size())) > 0) {
            got_any = true;
            ac_ace_bridge.process_packet(rx_buf.data(), static_cast<std::size_t>(n), out_sock, rcfg_.ip_display, rcfg_.porta_disp, dash_state_, dash_mtx_, router_, "AC");
        }
        while ((n = sock_ace.recv_from(rx_buf.data(), rx_buf.size())) > 0) {
            got_any = true;
            ac_ace_bridge.process_packet(rx_buf.data(), static_cast<std::size_t>(n), out_sock, rcfg_.ip_display, rcfg_.porta_disp, dash_state_, dash_mtx_, router_, "ACE");
        }
        while ((n = sock_rrre.recv_from(rx_buf.data(), rx_buf.size())) > 0) {
            got_any = true;
            rrre_bridge.process_packet(rx_buf.data(), static_cast<std::size_t>(n), out_sock, rcfg_.ip_display, rcfg_.porta_disp, dash_state_, dash_mtx_, router_);
        }
        while ((n = sock_pmr.recv_from(rx_buf.data(), rx_buf.size())) > 0) {
            got_any = true;
            pmr_bridge.process_packet(rx_buf.data(), static_cast<std::size_t>(n), out_sock, rcfg_.ip_display, rcfg_.porta_disp, dash_state_, dash_mtx_, router_);
        }
        const std::string active_now = active_sim();
        const bool pc_sim_active = (active_now == "PMR" || active_now == "Project Motor Racing" ||
                                    active_now == "ACC" || active_now == "AC" || active_now == "ACE" ||
                                    active_now == "LMU" || active_now == "RF2" || active_now == "RRRE");

        std::string sender_ip;
        while ((n = sock_gt7.recv_from(rx_buf.data(), rx_buf.size(), &sender_ip)) > 0) {
            if (pc_sim_active) continue;
            got_any = true;
            console_bridge.send_gt7_heartbeat(sock_gt7, sender_ip, 33739);
            console_bridge.process_packet(std::span<const uint8_t>{rx_buf.data(), static_cast<std::size_t>(n)}, out_sock, rcfg_.ip_display, rcfg_.porta_disp, dash_state_, dash_mtx_, router_);
        }
        while ((n = sock_f1c.recv_from(rx_buf.data(), rx_buf.size())) > 0) {
            if (pc_sim_active) continue;
            got_any = true;
            console_bridge.process_packet(std::span<const uint8_t>{rx_buf.data(), static_cast<std::size_t>(n)}, out_sock, rcfg_.ip_display, rcfg_.porta_disp, dash_state_, dash_mtx_, router_);
        }
        while ((n = sock_forza.recv_from(rx_buf.data(), rx_buf.size())) > 0) {
            if (pc_sim_active) continue;
            if (n != 232 && n != 311 && n != 324 && n != 331) continue;
            got_any = true;
            console_bridge.process_packet(std::span<const uint8_t>{rx_buf.data(), static_cast<std::size_t>(n)}, out_sock, rcfg_.ip_display, rcfg_.porta_disp, dash_state_, dash_mtx_, router_);
        }

        if (got_any) {
            last_rx_any = std::chrono::steady_clock::now();
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
    }
}

} // namespace osw
