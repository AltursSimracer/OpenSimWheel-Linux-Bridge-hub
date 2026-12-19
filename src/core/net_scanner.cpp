#include "osw/net_scanner.hpp"
#include "osw/udp_socket.hpp"
#include <fstream>
#include <sstream>
#include <filesystem>
#include <thread>
#include <mutex>
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <array>

#ifdef _WIN32
    #include <tlhelp32.h>
#else
    #include <sys/wait.h>
    #include <ifaddrs.h>
    #include <net/if.h>
#endif

namespace fs = std::filesystem;

namespace osw {

    bool ip_valido(const std::string& ip) {
        if (ip.empty()) return false;
#ifdef _WIN32
        UdpSocket ensure_wsa;
#endif
        sockaddr_in sa{};
        return ::inet_pton(AF_INET, ip.c_str(), &(sa.sin_addr)) == 1;
    }

    static std::string rileva_ip_per_tipo(bool solo_wifi) {
#ifndef _WIN32
        struct ifaddrs* ifaddr = nullptr;
        if (::getifaddrs(&ifaddr) == 0 && ifaddr != nullptr) {
            std::string found_ip;
            for (struct ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
                if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
                if (!(ifa->ifa_flags & IFF_UP) || (ifa->ifa_flags & IFF_LOOPBACK)) continue;
                std::string ifname = ifa->ifa_name ? ifa->ifa_name : "";
                if (ifname.rfind("virbr", 0) == 0 || ifname.rfind("docker", 0) == 0 ||
                    ifname.rfind("veth", 0) == 0 || ifname.rfind("br-", 0) == 0) continue;

                bool is_wifi = (ifname.rfind("wl", 0) == 0 || std::filesystem::exists("/sys/class/net/" + ifname + "/wireless"));
                bool is_wired = (!is_wifi && (ifname.rfind("en", 0) == 0 || ifname.rfind("eth", 0) == 0));

                if (solo_wifi && !is_wifi) continue;
                if (!solo_wifi && !is_wired) continue;

                char ip_buf[INET_ADDRSTRLEN]{};
                auto* sin = reinterpret_cast<sockaddr_in*>(ifa->ifa_addr);
                ::inet_ntop(AF_INET, &sin->sin_addr, ip_buf, sizeof(ip_buf));
                std::string cand_ip(ip_buf);
                if (ip_valido(cand_ip) && cand_ip.rfind("127.", 0) != 0 && cand_ip.rfind("169.254.", 0) != 0) {
                    found_ip = cand_ip;
                    break;
                }
            }
            ::freeifaddrs(ifaddr);
            if (!found_ip.empty()) return found_ip;
        }
#endif
        return "";
    }

    std::string rileva_ip_cablato() {
        return rileva_ip_per_tipo(false);
    }

    std::string rileva_ip_wifi() {
        return rileva_ip_per_tipo(true);
    }

    std::string rileva_ip_pc() {
        // Priorita' netta: 1) Cablato (Ethernet) se collegato -> 2) Wi-Fi se non c'e' cavo -> 3) Fallback
        std::string lan = rileva_ip_cablato();
        if (!lan.empty()) return lan;
        std::string wlan = rileva_ip_wifi();
        if (!wlan.empty()) return wlan;
#ifdef _WIN32
        UdpSocket ensure_wsa;
        SOCKET s = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (s != INVALID_SOCKET) {
#else
        int s = ::socket(AF_INET, SOCK_DGRAM, 0);
        if (s >= 0) {
#endif
            sockaddr_in remote{};
            remote.sin_family = AF_INET;
            remote.sin_port = htons(80);
            ::inet_pton(AF_INET, "8.8.8.8", &remote.sin_addr);
            if (::connect(s, reinterpret_cast<sockaddr*>(&remote), sizeof(remote)) == 0) {
                sockaddr_in local{};
                socklen_t len = sizeof(local);
                if (::getsockname(s, reinterpret_cast<sockaddr*>(&local), &len) == 0) {
                    char buf[INET_ADDRSTRLEN]{};
                    ::inet_ntop(AF_INET, &local.sin_addr, buf, sizeof(buf));
                    std::string ip(buf);
#ifdef _WIN32
                    ::closesocket(s);
#else
                    ::close(s);
#endif
                    if (ip_valido(ip) && ip.rfind("127.", 0) != 0) return ip;
                }
            }
#ifdef _WIN32
            ::closesocket(s);
#else
            ::close(s);
#endif
        }
        return "127.0.0.1";
    }

    std::string cerca_display_in_rete(const std::string& ip_pc) {
        if (!ip_valido(ip_pc) || ip_pc.rfind("127.", 0) == 0) return "";
        size_t last_dot = ip_pc.rfind('.');
        if (last_dot == std::string::npos) return "";
        std::string prefisso = ip_pc.substr(0, last_dot);

        std::vector<std::string> attivi;
        std::mutex mtx;

        auto ping_range = [&](int start, int end) {
            for (int i = start; i <= end; ++i) {
                std::string target = prefisso + "." + std::to_string(i);
                if (target == ip_pc) continue;
#ifdef _WIN32
                std::string cmd = "ping -n 1 -w 500 " + target + " >nul 2>&1";
#else
                std::string cmd = "ping -c 1 -W 1 " + target + " >/dev/null 2>&1";
#endif
                if (std::system(cmd.c_str()) == 0) {
                    std::lock_guard<std::mutex> lk(mtx);
                    attivi.push_back(target);
                }
            }
        };

        std::vector<std::thread> workers;
        int step = 16;
        for (int i = 1; i <= 254; i += step) {
            workers.emplace_back(ping_range, i, std::min(254, i + step - 1));
        }
        for (auto& t : workers) t.join();

        const std::vector<std::string> mac_wifi = {
            "24:0a:c4", "30:ae:a4", "3c:71:bf", "84:cc:a8", "94:b9:7e",
            "a4:cf:12", "ac:67:b2", "c4:4f:33", "cc:50:e3", "d8:a0:1d",
            "dc:4f:22", "ec:fa:bc", "f0:08:d1", "f4:cf:a2"
        };

#ifdef _WIN32
        FILE* pipe = ::_popen("arp -a", "r");
        if (pipe) {
            char line_buf[256];
            while (std::fgets(line_buf, sizeof(line_buf), pipe)) {
                std::istringstream iss(line_buf);
                std::string ip, mac;
                if (iss >> ip >> mac) {
                    std::replace(mac.begin(), mac.end(), '-', ':');
                    std::transform(mac.begin(), mac.end(), mac.begin(), [](unsigned char c){ return std::tolower(c); });
                    if (std::find(attivi.begin(), attivi.end(), ip) != attivi.end()) {
                        for (const auto& m : mac_wifi) {
                            if (mac.rfind(m, 0) == 0) { ::_pclose(pipe); return ip; }
                        }
                    }
                }
            }
            ::_pclose(pipe);
        }
#else
        std::ifstream arp("/proc/net/arp");
        std::string line;
        std::getline(arp, line);
        while (std::getline(arp, line)) {
            std::istringstream iss(line);
            std::string ip, hw_type, flags, mac;
            if (iss >> ip >> hw_type >> flags >> mac) {
                std::transform(mac.begin(), mac.end(), mac.begin(), [](unsigned char c){ return std::tolower(c); });
                if (std::find(attivi.begin(), attivi.end(), ip) != attivi.end()) {
                    for (const auto& m : mac_wifi) {
                        if (mac.rfind(m, 0) == 0) return ip;
                    }
                }
            }
        }
#endif

        std::vector<std::string> candidati;
        for (const auto& h : attivi) {
            if (h.size() >= 2 && h.substr(h.size() - 2) != ".1" &&
                (h.size() < 4 || h.substr(h.size() - 4) != ".254")) {
                candidati.push_back(h);
            }
        }
        return (candidati.size() == 1) ? candidati[0] : "";
    }

    std::string rileva_gioco_attivo() {
        std::string all_cmds;
#ifdef _WIN32
        HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32 pe{};
            pe.dwSize = sizeof(PROCESSENTRY32);
            if (::Process32First(snap, &pe)) {
                do {
                    std::string exe(pe.szExeFile);
                    std::transform(exe.begin(), exe.end(), exe.begin(), [](unsigned char c){ return std::tolower(c); });
                    all_cmds += exe + "\n";
                } while (::Process32Next(snap, &pe));
            }
            ::CloseHandle(snap);
        }
#else
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator("/proc", ec)) {
            if (!entry.is_directory(ec)) continue;
            std::string fname = entry.path().filename().string();
            if (!std::all_of(fname.begin(), fname.end(), [](unsigned char c){ return std::isdigit(c); })) continue;
            std::ifstream cmdf(entry.path() / "cmdline", std::ios::binary);
            if (!cmdf.is_open()) continue;
            std::string content((std::istreambuf_iterator<char>(cmdf)), std::istreambuf_iterator<char>());
            for (char& c : content) if (c == '\0') c = ' ';
            std::transform(content.begin(), content.end(), content.begin(), [](unsigned char c){ return std::tolower(c); });
            all_cmds += content + "\n";
        }
#endif

        if (all_cmds.find("assettocorsaevo.exe") != std::string::npos)
            return "ACE (Assetto Corsa EVO)";
        if (all_cmds.find("acs.exe") != std::string::npos || all_cmds.find("acs_pro.exe") != std::string::npos)
            return "AC (Assetto Corsa)";
        if (all_cmds.find("rrre64.exe") != std::string::npos || all_cmds.find("rrre.exe") != std::string::npos)
            return "RRRE (RaceRoom)";
        if (all_cmds.find("rfactor2.exe") != std::string::npos)
            return "rF2 (rFactor 2)";
        if (all_cmds.find("le mans ultimate.exe") != std::string::npos || all_cmds.find("lemansultimate.exe") != std::string::npos)
            return "LMU (Le Mans Ultimate)";
        if (all_cmds.find("ac2-win64-shipping.exe") != std::string::npos || all_cmds.find("acc.exe") != std::string::npos)
            return "ACC (Assetto Corsa Competizione)";
        if (all_cmds.find("projectmotorracing.exe") != std::string::npos || all_cmds.find("pmr.exe") != std::string::npos)
            return "PMR (Project Motor Racing)";

        return "Nessuno (seleziona sotto)";
    }

    std::map<std::string, std::string> ottieni_testi_lingua(const IniConfig& cfg, const std::string& lingua) {
        std::string lc = lingua;
        std::transform(lc.begin(), lc.end(), lc.begin(), [](unsigned char c){ return std::tolower(c); });
        if (lc.empty()) lc = "en";

        std::map<std::string, std::string> testi = {
            {"title", "OpenSimWheel Linux Bridge"},
            {"text", "Verify or edit network parameters:"},
            {"label_nic", "PC Local IP"},
            {"label_ip", "Display / Wheel IP"},
            {"label_vport", "Display UDP Port"},
            {"label_gport", "Game UDP Port"},
            {"label_lang", "Language"},
            {"info_title", "OSW Linux Hub Active"},
            {"info_text", "Telemetry active!"},
            {"info_ok", "OK"},
            {"btn_ok", "Start Telemetry"},
            {"btn_cancel", "Exit"},
            {"err_title", "Network Error"},
            {"err_bind", "Socket bind error!"}
        };

        std::string sec = cfg.has_section(lc) ? lc : (cfg.has_section("en") ? "en" : "");
        if (!sec.empty()) {
            for (auto& [k, v] : testi) {
                if (cfg.has_option(sec, k)) {
                    std::string val = cfg.get(sec, k, v);
                    size_t pos = 0;
                    while ((pos = val.find("\\n", pos)) != std::string::npos) {
                        val.replace(pos, 2, "\n");
                        pos += 1;
                    }
                    v = val;
                }
            }
        }
        return testi;
    }

#ifndef _WIN32
    static int run_zenity_with_locale(const std::vector<std::string>& opzioni, const std::string& locale, std::string* stdout_out) {
        std::array<int, 2> pipefd{};
        if (::pipe(pipefd.data()) != 0) return 1;

        pid_t pid = ::fork();
        if (pid == 0) {
            ::close(pipefd.at(0));
            ::dup2(pipefd.at(1), STDOUT_FILENO);
            ::close(pipefd.at(1));
            ::setenv("LANG", locale.c_str(), 1);
            ::setenv("LC_ALL", locale.c_str(), 1);

            std::vector<char*> args;
            args.push_back(const_cast<char*>("zenity"));
            for (const auto& opt : opzioni) args.push_back(const_cast<char*>(opt.c_str()));
            args.push_back(nullptr);

            ::execvp("zenity", args.data());
            ::_exit(127);
        }

        ::close(pipefd.at(1));
        std::string out;
        std::array<char, 512> buf{};
        ssize_t n;
        while ((n = ::read(pipefd.at(0), buf.data(), buf.size())) > 0) {
            out.append(buf.data(), static_cast<size_t>(n));
        }
        ::close(pipefd.at(0));

        int status = 0;
        ::waitpid(pid, &status, 0);
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
        if (stdout_out) *stdout_out = out;
        return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    }
#endif

    int lancia_finestra_zenity(const std::vector<std::string>& opzioni, const std::string& lingua, std::string* stdout_out) {
#ifdef _WIN32
        if (stdout_out) stdout_out->clear();
        std::string title = "OpenSimWheel", text;
        bool is_msg = false, is_err = false, is_forms = false;
        for (const auto& o : opzioni) {
            if (o == "--info") is_msg = true; else if (o == "--forms") is_forms = true;
            else if (o == "--error") { is_msg = true; is_err = true; }
            else if (o.rfind("--title=", 0) == 0) title = o.substr(8);
            else if (o.rfind("--text=", 0) == 0) text = o.substr(7);
        }
        if (is_msg && !text.empty()) {
            ::MessageBoxA(nullptr, text.c_str(), title.c_str(), MB_OK | (is_err ? MB_ICONERROR : MB_ICONINFORMATION));
            return 0;
        }
        if (is_forms) return 0;
        return 1;
#else
        std::string lc = lingua;
        std::transform(lc.begin(), lc.end(), lc.begin(), [](unsigned char c){ return std::tolower(c); });
        std::string loc = "C.UTF-8";
        if (lc == "it") loc = "it_IT.UTF-8";
        else if (lc == "en") loc = "en_US.UTF-8";
        else if (lc == "fr") loc = "fr_FR.UTF-8";
        else if (lc == "es") loc = "es_ES.UTF-8";
        else if (lc == "de") loc = "de_DE.UTF-8";

        std::string out;
        int rc = run_zenity_with_locale(opzioni, loc, &out);
        if (rc != 0 && out.empty()) {
            rc = run_zenity_with_locale(opzioni, "C.UTF-8", &out);
        }
        if (stdout_out) *stdout_out = out;
        return rc;
#endif
    }

} // namespace osw

