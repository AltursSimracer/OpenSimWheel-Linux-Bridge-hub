#include "osw/rf2_bridge.hpp"
#include "osw/f1_udp_protocol.hpp"
#ifdef _WIN32
#include <tlhelp32.h>
#include <psapi.h>
#else
#include <sys/uio.h>
#endif
#include <fstream>
#include <sstream>
#include <filesystem>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <numeric>

namespace fs = std::filesystem;

namespace osw {

    static bool read_proc_mem(ProcessId pid, uintptr_t addr, void* out_buf, size_t size) {
        if (pid <= 0 || addr == 0 || !out_buf || size == 0) return false;
#ifdef _WIN32
        HANDLE h = ::OpenProcess(PROCESS_VM_READ, FALSE, pid);
        if (!h) return false;
        SIZE_T br = 0;
        BOOL ok = ::ReadProcessMemory(h, reinterpret_cast<LPCVOID>(addr), out_buf, size, &br);
        ::CloseHandle(h);
        return ok && br == size;
#else
        iovec local_iov{out_buf, size};
        iovec remote_iov{reinterpret_cast<void*>(addr), size};
        ssize_t n = ::process_vm_readv(pid, &local_iov, 1, &remote_iov, 1, 0);
        return n == static_cast<ssize_t>(size);
#endif
    }

    static std::pair<ProcessId, bool> find_rf2_or_lmu_pid() {
#ifdef _WIN32
        HANDLE snap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return {0, false};
        PROCESSENTRY32 pe{}; pe.dwSize = sizeof(PROCESSENTRY32);
        if (::Process32First(snap, &pe)) {
            do {
                std::string exe(pe.szExeFile);
                if (exe.find("Le Mans Ultimate.exe") != std::string::npos) { ::CloseHandle(snap); return {pe.th32ProcessID, true}; }
                if (exe.find("rFactor2.exe") != std::string::npos) { ::CloseHandle(snap); return {pe.th32ProcessID, false}; }
            } while (::Process32Next(snap, &pe));
        }
        ::CloseHandle(snap); return {0, false};
#else
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator("/proc", ec)) {
            if (!entry.is_directory(ec)) continue;
            std::string fname = entry.path().filename().string();
            if (!std::all_of(fname.begin(), fname.end(), ::isdigit)) continue;
            std::string cmd;
            try {
                std::ifstream f(entry.path() / "cmdline", std::ios::binary);
                if (!f.is_open()) continue;
                cmd.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            } catch (...) { continue; }
            if (cmd.find("--type=") != std::string::npos) continue;
            if (cmd.find("steam-runtime") != std::string::npos ||
                cmd.find("reaper") != std::string::npos ||
                cmd.find("srt-bwrap") != std::string::npos ||
                cmd.find("pv-adverb") != std::string::npos ||
                cmd.find("proton") != std::string::npos ||
                cmd.find("steam.exe") != std::string::npos) continue;
            if (cmd.find("Le Mans Ultimate.exe") != std::string::npos) return {static_cast<ProcessId>(std::stoi(fname)), true};
            if (cmd.find("rFactor2.exe") != std::string::npos) return {static_cast<ProcessId>(std::stoi(fname)), false};
        }
        return {0, false};
#endif
    }

    static std::vector<std::pair<uintptr_t, size_t>> get_rw_regions(ProcessId pid) {
        std::vector<std::pair<uintptr_t, size_t>> regions;
#ifdef _WIN32
        HANDLE h = ::OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        if (!h) return regions;
        MEMORY_BASIC_INFORMATION mbi{}; uintptr_t addr = 0x1000000;
        while (::VirtualQueryEx(h, reinterpret_cast<LPCVOID>(addr), &mbi, sizeof(mbi)) == sizeof(mbi)) {
            if (mbi.State == MEM_COMMIT && (mbi.Protect & PAGE_READWRITE) && !(mbi.Protect & PAGE_GUARD)) {
                if (mbi.RegionSize >= 0x10000 && mbi.RegionSize <= 0x10000000)
                    regions.emplace_back(reinterpret_cast<uintptr_t>(mbi.BaseAddress), mbi.RegionSize);
            }
            uintptr_t next = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
            if (next <= addr) break;
            addr = next;
        }
        ::CloseHandle(h);
#else
        std::ifstream maps("/proc/" + std::to_string(pid) + "/maps");
        std::string line;
        while (std::getline(maps, line)) {
            size_t dash = line.find('-'), space = line.find(' ');
            if (dash == std::string::npos || space == std::string::npos || space + 4 >= line.size()) continue;
            std::string perms = line.substr(space + 1, 4);
            if (perms.rfind("rw-", 0) != 0 || (perms.at(3) != 'p' && perms.at(3) != 's')) continue;
            uintptr_t start = std::stoull(line.substr(0, dash), nullptr, 16), end = std::stoull(line.substr(dash + 1, space - dash - 1), nullptr, 16);
            size_t sz = end - start;
            if (sz >= 0x10000 && sz <= 0x10000000 && start >= 0x1000000) regions.emplace_back(start, sz);
        }
#endif
        return regions;
    }

    static bool is_process_alive(ProcessId pid) {
        if (pid <= 0) return false;
#ifdef _WIN32
        HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!h) return false;
        DWORD code = 0; BOOL ok = ::GetExitCodeProcess(h, &code); ::CloseHandle(h);
        return ok && code == STILL_ACTIVE;
#else
        return fs::exists("/proc/" + std::to_string(pid));
#endif
    }

    static uintptr_t scan_wheels_ram(ProcessId pid, const std::vector<std::pair<uintptr_t, size_t>>& regions) {
        std::vector<uint8_t> buf;
        for (const auto& [base, sz] : regions) {
            if (sz < 4096) continue;
            buf.resize(sz);
            if (!read_proc_mem(pid, base, buf.data(), sz)) continue;
            for (size_t align : {size_t(0), size_t(4)}) {
                if (sz <= align + 130 * 8) continue;
                size_t n8 = (sz - align) / 8;
                for (size_t i = 0; i + 128 < n8; ++i) {
                    const uint8_t* p = buf.data() + align + i * 8;
                    auto d = [&](size_t idx) {
                        double v = 0.0;
                        std::memcpy(&v, p + idx * 8, 8);
                        return v;
                    };
                    double d0 = d(0), d2 = d(2), d3 = d(3), d4 = d(4);
                    if (d0 >= 275.0 && d0 <= 430.0 && d2 >= 275.0 && d2 <= 430.0 &&
                        d3 >= 275.0 && d3 <= 430.0 && d4 >= 275.0 && d4 <= 430.0) {
                        if (d(26) > 0.01 && d(26) <= 1.0001 && d(28) >= 80.0 && d(28) <= 360.0 &&
                            d(58) > 0.01 && d(58) <= 1.0001 && d(60) >= 80.0 && d(60) <= 360.0 &&
                            d(90) > 0.01 && d(90) <= 1.0001 && d(92) >= 80.0 && d(92) <= 360.0 &&
                            d(122) > 0.01 && d(122) <= 1.0001 && d(124) >= 80.0 && d(124) <= 360.0) {
                            return base + align + i * 8;
                            }
                        }
                }
            }
        }
        return 0;
    }

    static uintptr_t scan_engine_ram(ProcessId pid, const std::vector<std::pair<uintptr_t, size_t>>& regions, size_t& out_gear_off) {
        out_gear_off = 632;
        std::vector<std::pair<uintptr_t, std::pair<double, size_t>>> candidati;
        std::vector<uint8_t> buf;
        for (auto it = regions.rbegin(); it != regions.rend(); ++it) {
            uintptr_t base = it->first;
            size_t sz = it->second;
            if (sz < 1024) continue;
            buf.resize(sz);
            if (!read_proc_mem(pid, base, buf.data(), sz)) continue;
            for (size_t align : {size_t(0), size_t(4)}) {
                if (sz <= align + 672) continue;
                size_t max_off = sz - 656;
                for (size_t off = align; off < max_off; off += 8) {
                    double om = 0.0, t1 = 0.0, fl = 0.0, t2 = 0.0;
                    std::memcpy(&om, buf.data() + off, 8);
                    if (om >= 45.0 && om <= 2500.0 && std::fmod(om, 1.0) != 0.0) {
                        std::memcpy(&t1, buf.data() + off + 48, 8);
                        std::memcpy(&fl, buf.data() + off + 56, 8);
                        std::memcpy(&t2, buf.data() + off + 64, 8);
                        if (t1 >= 290.0 && t1 <= 470.0 && fl == 1.0 && t2 >= 290.0 && t2 <= 470.0) {
                            for (size_t goff : {size_t(632), size_t(768)}) {
                                if (off + goff + 12 > sz) continue;
                                std::array<int32_t, 3> gchk{};
                                if (read_proc_mem(pid, base + off + goff, gchk.data(), 12)) {
                                    if (gchk.at(0) >= 4 && gchk.at(0) <= 9 &&
                                        gchk.at(1) >= -1 && gchk.at(1) <= gchk.at(0) &&
                                        gchk.at(1) == gchk.at(2)) {
                                        candidati.emplace_back(base + off, std::make_pair(om, goff));
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        if (candidati.empty()) return 0;
        if (candidati.size() == 1) {
            out_gear_off = candidati.front().second.second;
            return candidati.front().first;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(60));
        uintptr_t migliore = 0;
        size_t best_goff = candidati.front().second.second;
        double max_delta = 0.02;
        for (const auto& [addr, info] : candidati) {
            double new_om = 0.0;
            if (read_proc_mem(pid, addr, &new_om, 8)) {
                double delta = std::abs(new_om - info.first);
                if (delta > max_delta) {
                    max_delta = delta;
                    migliore = addr;
                    best_goff = info.second;
                }
            }
        }
        out_gear_off = best_goff;
        return (migliore != 0) ? migliore : candidati.front().first;
    }

    static uintptr_t scan_battery_ram(ProcessId pid, const std::vector<std::pair<uintptr_t, size_t>>& regions) {
        std::vector<uint8_t> buf;
        for (const auto& [base, sz] : regions) {
            if (sz > 128 * 1024 * 1024 || sz < 64) continue;
            buf.resize(sz);
            if (!read_proc_mem(pid, base, buf.data(), sz)) continue;
            for (size_t off = 24; off + 16 < sz; off += 8) {
                double bat = 0.0;
                std::memcpy(&bat, buf.data() + off, 8);
                if (bat >= 0.005 && bat <= 1.0001 && std::fmod(bat * 1000.0, 1.0) != 0.0) {
                    double k1 = 0.0, k2 = 0.0, k3 = 0.0;
                    std::memcpy(&k1, buf.data() + off - 24, 8);
                    std::memcpy(&k2, buf.data() + off - 16, 8);
                    std::memcpy(&k3, buf.data() + off - 8, 8);
                    if (k1 > 285.0 && k1 < 420.0 && k2 > 285.0 && k2 < 420.0 && k3 > 285.0 && k3 < 420.0) {
                        if (std::abs(k1 - k2) < 15.0 && std::abs(k2 - k3) < 15.0) {
                            return base + off;
                        }
                    }
                }
            }
        }
        return 0;
    }
    Rf2Bridge::Rf2Bridge() : start_mono_(std::chrono::steady_clock::now()) {}

    Rf2Bridge::~Rf2Bridge() {
        stop();
    }

    void Rf2Bridge::stop() {
        http_running_ = false;
        if (http_thread_.joinable()) {
            http_thread_.join();
        }
    }

    double Rf2Bridge::filter_temp(const std::string& key, double raw_val, double fallback, double alpha) {
        if (!std::isfinite(raw_val) || raw_val < 2.0 || raw_val > 165.0) {
            raw_val = fallback;
        }
        auto it = tyre_ema_.find(key);
        double filtrato = raw_val;
        if (it != tyre_ema_.end() && std::abs(raw_val - it->second) <= 35.0) {
            filtrato = (it->second * (1.0 - alpha)) + (raw_val * alpha);
        }
        tyre_ema_[key] = filtrato;
        return std::round(filtrato * 10.0) / 10.0;
    }

    void Rf2Bridge::bg_scan_worker(ProcessId target_pid) {
        auto regions = get_rw_regions(target_pid);
        static int bat_tries = 0;
        if (bat_addr_ == 0 && bat_tries < 2) {
            ++bat_tries;
            bat_addr_ = scan_battery_ram(target_pid, regions);
        }
        if (engine_addr_ == 0) {
            size_t found_goff = 632;
            uintptr_t e_addr = scan_engine_ram(target_pid, regions, found_goff);
            if (e_addr != 0) {
                engine_addr_ = e_addr;
                gear_addr_ = e_addr + found_goff;
            }
        }
        if (wheels_addr_ == 0) {
            wheels_addr_ = scan_wheels_ram(target_pid, regions);
        }
        scan_running_ = false;
    }

    static std::string http_get_local(int port, const std::string& path) {
#ifdef _WIN32
        UdpSocket ensure_wsa; SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0);
        if (s == INVALID_SOCKET) return "";
        DWORD tv = 150;
        ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
        ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&tv), sizeof(tv));
#else
        int s = ::socket(AF_INET, SOCK_STREAM, 0);
        if (s < 0) return "";
        timeval tv{0, 150000};
        ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
        sockaddr_in addr{}; addr.sin_family = AF_INET; addr.sin_port = htons(static_cast<uint16_t>(port));
        ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
        if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
#ifdef _WIN32
            ::closesocket(s);
#else
            ::close(s);
#endif
            return "";
        }
        std::string req = "GET " + path + " HTTP/1.1\r\nHost: localhost:" + std::to_string(port) + "\r\nConnection: close\r\n\r\n";
        #ifdef _WIN32
        ::send(s, req.data(), static_cast<int>(req.size()), 0);
#else
        ::send(s, req.data(), req.size(), 0);
#endif
        std::string resp; std::array<char, 2048> buf{};
        while (true) {
            auto n = ::recv(s, buf.data(), static_cast<int>(buf.size()), 0);
            if (n <= 0) break;
            resp.append(buf.data(), static_cast<size_t>(n));
        }
#ifdef _WIN32
        ::closesocket(s);
#else
        ::close(s);
#endif
        size_t body_pos = resp.find("\r\n\r\n");
        if (body_pos == std::string::npos) return "";
        std::string body = resp.substr(body_pos + 4);
        size_t json_start = body.find_first_of("[{");
        if (json_start != std::string::npos && json_start > 0) {
            body = body.substr(json_start);
        }
        return body;
    }

    static double rf2_json_num(const std::string& obj, const std::string& key, double def_val = 0.0) {
        std::string needle = "\"" + key + "\":";
        size_t pos = obj.find(needle);
        if (pos == std::string::npos) return def_val;
        pos += needle.size();
        while (pos < obj.size() && (obj.at(pos) == ' ' || obj.at(pos) == '"')) ++pos;
        try {
            return std::stod(obj.substr(pos));
        } catch (...) {
            return def_val;
        }
    }

    static std::string rf2_json_str(const std::string& obj, const std::string& key, const std::string& def_val = "") {
        std::string needle = "\"" + key + "\":\"";
        size_t pos = obj.find(needle);
        if (pos == std::string::npos) return def_val;
        pos += needle.size();
        size_t end = obj.find('"', pos);
        return (end != std::string::npos) ? obj.substr(pos, end - pos) : def_val;
    }

    static bool rf2_json_bool(const std::string& obj, const std::string& key) {
        return obj.find("\"" + key + "\":true") != std::string::npos;
    }

    void Rf2Bridge::http_poll_loop() {
        double last_sess = 0.0;
        while (http_running_) {
            double now = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
            std::array<int, 4> ports = is_lmu_
            ? std::array<int, 4>{active_port_, 6397, 5397, 5396}
            : std::array<int, 4>{active_port_, 5397, 6397, 5396};

            if (now - last_sess >= 5.0) {
                last_sess = now;
                for (int p : ports) {
                    std::string sinfo = http_get_local(p, "/rest/watch/sessionInfo");
                    if (!sinfo.empty()) {
                        int ld = static_cast<int>(rf2_json_num(sinfo, "lapDistance", 0.0));
                        double at = rf2_json_num(sinfo, "ambientTemp", 22.0);
                        double tt = rf2_json_num(sinfo, "trackTemp", 28.0);
                        std::lock_guard<std::mutex> lk(rest_mtx_);
                        if (ld > 500) track_len_m_ = ld;
                        air_temp_ = static_cast<int>(std::round(at));
                        track_temp_ = static_cast<int>(std::round(tt));
                        break;
                    }
                }
            }

            for (int p : ports) {
                std::string standings = http_get_local(p, "/rest/watch/standings");
                size_t arr_pos = standings.find('[');
                if (arr_pos != std::string::npos) {
                    std::string found_obj;
                    size_t cursor = arr_pos;
                    while ((cursor = standings.find("\"driverName\"", cursor)) != std::string::npos) {
                        size_t obj_start = std::string::npos;
                        int back_d = 0;
                        for (size_t k = cursor; k > arr_pos; --k) {
                            if (standings[k] == '}') ++back_d;
                            else if (standings[k] == '{') {
                                if (back_d == 0) { obj_start = k; break; }
                                --back_d;
                            }
                        }
                        if (obj_start == std::string::npos) break;
                        int depth = 0;
                        size_t obj_end = std::string::npos;
                        for (size_t i = obj_start; i < standings.size(); ++i) {
                            if (standings[i] == '{') ++depth;
                            else if (standings[i] == '}') {
                                --depth;
                                if (depth == 0) { obj_end = i; break; }
                            }
                        }
                        if (obj_end == std::string::npos) break;
                        std::string obj = standings.substr(obj_start, obj_end - obj_start + 1);
                        bool is_me = rf2_json_bool(obj, "player") || rf2_json_bool(obj, "focus");
                        if (found_obj.empty() || is_me) {
                            found_obj = obj;
                            if (is_me) break;
                        }
                        cursor = obj_end + 1;
                    }
                    if (!found_obj.empty()) {
                        std::lock_guard<std::mutex> lk(rest_mtx_);
                        active_port_ = p;
                        cached_player_json_ = std::move(found_obj);
                    }
                    break;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    }
    void Rf2Bridge::tick(const UdpSocket& out_sock,
                         const std::string& ip_display,
                         uint16_t porta_display,
                         DashState& dash_state,
                         std::mutex& dash_mtx,
                         MultiProtocolRouter& router) {
        double tempo = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
        float session_time = std::chrono::duration<float>(std::chrono::steady_clock::now() - start_mono_).count();

        if (!http_running_.exchange(true)) {
            http_thread_ = std::thread(&Rf2Bridge::http_poll_loop, this);
        }

        if (!is_process_alive(pid_)) {
            auto [found_pid, found_lmu] = find_rf2_or_lmu_pid();
            pid_ = found_pid;
            is_lmu_ = found_lmu;
            engine_addr_ = 0;
            gear_addr_ = 0;
            wheels_addr_ = 0;
            bat_addr_ = 0;
            if (pid_ <= 0) return;
        }

            std::string player_json;
            int track_len_m = 5800, air_temp = 22, track_temp = 28;
            {
                std::lock_guard<std::mutex> lk(rest_mtx_);
                player_json = cached_player_json_;
                track_len_m = track_len_m_;
                air_temp = air_temp_;
                track_temp = track_temp_;
            }

            double vel_ms = 0.0;
            size_t cv_pos = player_json.find("\"carVelocity\"");
            if (cv_pos != std::string::npos) {
                vel_ms = rf2_json_num(player_json.substr(cv_pos, 160), "velocity", 0.0);
            } else {
                vel_ms = rf2_json_num(player_json, "velocity", 0.0);
            }
            int speed_kmh = std::clamp(static_cast<int>(std::round(vel_ms * 3.6)), 0, 400);

            bool in_gar_now = rf2_json_bool(player_json, "inGarageStall");

        if (!in_gar_now && (wheels_addr_ == 0 || engine_addr_ == 0 || gear_addr_ == 0) &&
            !scan_running_.load() && (tempo - last_scan_ts_ >= 5.0)) {
            last_scan_ts_ = tempo;
            scan_running_ = true;
            std::thread(&Rf2Bridge::bg_scan_worker, this, pid_).detach();
        }
            if (in_gar_now) {
                engine_addr_ = 0;
                gear_addr_ = 0;
                wheels_addr_ = 0;
                last_scan_ts_ = 0.0;
            } else if (prev_in_garage_ && !in_gar_now) {
                engine_addr_ = 0;
                gear_addr_ = 0;
                last_scan_ts_ = 0.0;
            }
            prev_in_garage_ = in_gar_now;

            std::string car_class = rf2_json_str(player_json, "carClass", "");
            std::string veh_name = rf2_json_str(player_json, "vehicleName", "");
            std::string veh_id = car_class + "_" + veh_name;
            if (veh_id != "_" && last_veh_ != veh_id) {
                last_veh_ = veh_id;
                max_rpm_ = 0;
                engine_addr_ = 0;
                gear_addr_ = 0;
                wheels_addr_ = 0;
                bat_addr_ = 0;
                last_scan_ts_ = 0.0;
            }

            if (max_rpm_ == 0) {
                std::string upper_txt = car_class + " " + veh_name;
                std::transform(upper_txt.begin(), upper_txt.end(), upper_txt.begin(), ::toupper);
                if (upper_txt.find("F1") != std::string::npos || upper_txt.find("FORMULA") != std::string::npos ||
                    upper_txt.find("INDY") != std::string::npos || upper_txt.find("OPEN") != std::string::npos ||
                    upper_txt.find("TATUUS") != std::string::npos || upper_txt.find("GP3") != std::string::npos) {
                    max_rpm_ = 11800;
                    } else if (upper_txt.find("LMP") != std::string::npos || upper_txt.find("HYPER") != std::string::npos ||
                        upper_txt.find("PROTO") != std::string::npos || upper_txt.find("DPI") != std::string::npos ||
                        upper_txt.find("ORECA") != std::string::npos || upper_txt.find("P2") != std::string::npos) {
                        max_rpm_ = 9000;
                        } else {
                            max_rpm_ = 8050;
                        }
            }

            int gear_raw = 0;
            double rpm_raw = 0.0;
            bool got_rpm = false;

            if (engine_addr_ != 0) {
                std::array<double, 9> ebuf{};
                if (read_proc_mem(pid_, engine_addr_, ebuf.data(), sizeof(ebuf))) {
                    double omega = ebuf.at(0);
                    double lim_omega = ebuf.at(4);
                    double t1_k = ebuf.at(6);
                    double fl_one = ebuf.at(7);
                    double t2_k = ebuf.at(8);
                    if (omega >= 0.0 && omega <= 2500.0 && t1_k >= 280.0 && t1_k <= 480.0 && fl_one == 1.0 && t2_k >= 280.0 && t2_k <= 480.0) {
                        rpm_raw = std::clamp(omega * 9.54929659 * 2.04, 0.0, 20000.0);
                        (void)lim_omega;
                        // Auto-calibrazione dinamica sul picco reale del motore (evita falsi limiti a 14000 RPM)
                        if (rpm_raw > max_rpm_ && rpm_raw <= 20000.0) {
                            max_rpm_ = static_cast<int>(std::round(rpm_raw));
                        }
                        got_rpm = true;
                    } else {
                        engine_addr_ = 0;
                        gear_addr_ = 0;
                    }
                }
            }

            if (gear_addr_ != 0 && got_rpm) {
                std::array<int32_t, 3> gbuf{};
                if (read_proc_mem(pid_, gear_addr_, gbuf.data(), sizeof(gbuf))) {
                    if (gbuf.at(0) >= 4 && gbuf.at(0) <= 9 && gbuf.at(1) >= -1 && gbuf.at(1) <= gbuf.at(0) && gbuf.at(1) == gbuf.at(2)) {
                        gear_raw = gbuf.at(1);
                    }
                }
            }
            std::array<double, 4> core_c{28.0, 28.0, 28.0, 28.0};
            std::array<double, 4> surf_avg_c{28.0, 28.0, 28.0, 28.0};
            std::array<std::array<double, 3>, 4> imo_c{{{28.0, 28.0, 28.0}, {28.0, 28.0, 28.0}, {28.0, 28.0, 28.0}, {28.0, 28.0, 28.0}}};
            std::array<double, 4> press_psi{0.0, 0.0, 0.0, 0.0};
            std::array<double, 4> wear_rem{100.0, 100.0, 100.0, 100.0};

            if (wheels_addr_ != 0) {
                std::array<uint8_t, 1024> wbuf{};
                if (read_proc_mem(pid_, wheels_addr_, wbuf.data(), wbuf.size())) {
                    bool valid_w = true;
                    for (size_t w = 0; w < 4; ++w) {
                        size_t off = w * 256;
                        double t_carc_k = 0.0, t1_k = 0.0, t2_k = 0.0, t3_k = 0.0, w_raw = 0.0, p_kpa = 0.0;
                        std::memcpy(&t_carc_k, wbuf.data() + off, 8);
                        std::memcpy(&t1_k, wbuf.data() + off + 16, 8);
                        std::memcpy(&t2_k, wbuf.data() + off + 24, 8);
                        std::memcpy(&t3_k, wbuf.data() + off + 32, 8);
                        std::memcpy(&w_raw, wbuf.data() + off + 208, 8);
                        std::memcpy(&p_kpa, wbuf.data() + off + 224, 8);

                        if (t_carc_k < 260.0 || t_carc_k > 450.0 || t2_k < 260.0 || t2_k > 450.0) {
                            valid_w = false;
                            break;
                        }
                        double c_f = filter_temp("c_" + std::to_string(w), t_carc_k - 273.15);
                        double s1 = filter_temp("s1_" + std::to_string(w), t1_k - 273.15);
                        double s2 = filter_temp("s2_" + std::to_string(w), t2_k - 273.15);
                        double s3 = filter_temp("s3_" + std::to_string(w), t3_k - 273.15);
                        std::array<double, 3> raw_imo = (w == 0 || w == 2) ? std::array<double, 3>{s3, s2, s1} : std::array<double, 3>{s1, s2, s3};
                        core_c.at(w) = c_f;
                        imo_c.at(w) = raw_imo;
                        surf_avg_c.at(w) = std::round(((raw_imo.at(0) + raw_imo.at(1) + raw_imo.at(2)) / 3.0) * 10.0) / 10.0;
                        if (std::isfinite(p_kpa) && p_kpa >= 20.0 && p_kpa <= 400.0) {
                            press_psi.at(w) = std::round(p_kpa * 0.1450377 * 10.0) / 10.0;
                        }
                        if (std::isfinite(w_raw) && w_raw >= 0.0 && w_raw <= 1.001) {
                            wear_rem.at(w) = std::round(std::clamp(w_raw * 100.0, 0.0, 100.0) * 10.0) / 10.0;
                        }
                    }
                    if (!valid_w) wheels_addr_ = 0;
                } else {
                    wheels_addr_ = 0;
                }
            }

            double fuel_frac = rf2_json_num(player_json, "fuelFraction", 0.5);
            double fuel_val = std::round(fuel_frac * 1000.0) / 10.0;
            int pos = std::max(1, static_cast<int>(rf2_json_num(player_json, "position", 1.0)));
            int current_lap = std::max(1, static_cast<int>(rf2_json_num(player_json, "lapsCompleted", 0.0)) + 1);
            double lap_dist = std::max(0.0, rf2_json_num(player_json, "lapDistance", 0.0));
            bool pitting = rf2_json_bool(player_json, "pitting");

            double cur_lap_time = std::max(0.0, rf2_json_num(player_json, "timeIntoLap", 0.0));
            if (cur_lap_time <= 0.0) {
                double lap_start_et = rf2_json_num(player_json, "lapStartET", 0.0);
                double cur_et = rf2_json_num(player_json, "currentET", 0.0);
                if (cur_et > lap_start_et && lap_start_et >= 0.0) cur_lap_time = std::round((cur_et - lap_start_et) * 1000.0) / 1000.0;
            }

            bool nuovo_giro = (local_last_lap_ != current_lap) || (local_last_dist_ > 500.0 && lap_dist < 100.0);
            bool rest_avanza = (cur_lap_time > 0.0 && std::abs(cur_lap_time - prev_rest_lap_) > 0.0005);
            prev_rest_lap_ = cur_lap_time;

            if (rest_avanza && !nuovo_giro) {
                local_lap_start_ = tempo - cur_lap_time;
                local_last_lap_ = current_lap;
            } else if (in_gar_now && speed_kmh == 0 && lap_dist < 10.0 && local_lap_start_ < 0.0) {
                local_lap_start_ = tempo;
                local_last_lap_ = current_lap;
                cur_lap_time = 0.0;
            } else {
                if (local_lap_start_ < 0.0 || nuovo_giro) {
                    local_lap_start_ = tempo;
                    local_last_lap_ = current_lap;
                }
                cur_lap_time = std::round(std::max(0.0, tempo - local_lap_start_) * 1000.0) / 1000.0;
            }
            local_last_dist_ = lap_dist;

            double last_lap_time = std::max(0.0, rf2_json_num(player_json, "lastLapTime", 0.0));
            double best_lap_time = std::max(0.0, rf2_json_num(player_json, "bestLapTime", 0.0));
            double cur_s1 = std::max(0.0, rf2_json_num(player_json, "currentSectorTime1", 0.0));
            double cur_s2_cum = std::max(0.0, rf2_json_num(player_json, "currentSectorTime2", 0.0));
            double last_s1 = std::max(0.0, rf2_json_num(player_json, "lastSectorTime1", 0.0));
            double last_s2_cum = std::max(0.0, rf2_json_num(player_json, "lastSectorTime2", 0.0));

            double s1_sec = (cur_s1 > 0.0) ? (last_valid_s1_ = cur_s1) : ((last_s1 > 0.0) ? (last_valid_s1_ = last_s1) : last_valid_s1_);
            double s2_sec = (cur_s2_cum > cur_s1 && cur_s1 > 0.0) ? (last_valid_s2_ = cur_s2_cum - cur_s1)
            : ((last_s2_cum > last_s1 && last_s1 > 0.0) ? (last_valid_s2_ = last_s2_cum - last_s1) : last_valid_s2_);
            double s3_sec = (last_lap_time > 0.0 && last_s2_cum > 0.0 && last_lap_time > last_s2_cum) ? (last_lap_time - last_s2_cum) : 0.0; (void)s3_sec;

            if (fuel_last_val_ >= 0.0 && std::abs(fuel_val - fuel_last_val_) > 0.5) fuel_start_val_ = fuel_val;
            fuel_last_val_ = fuel_val;

        if (in_gar_now || pitting) {
            fuel_start_val_ = fuel_val;
            fuel_last_lap_ = current_lap;
        } else if (current_lap != fuel_last_lap_) {
            if (fuel_last_lap_ > 0 && current_lap > fuel_last_lap_ && fuel_start_val_ > fuel_val) {
                double usato = fuel_start_val_ - fuel_val;
                if (usato >= 0.2 && usato <= 15.0) {
                    fuel_history_.push_back(usato);
                    if (fuel_history_.size() > 5) fuel_history_.erase(fuel_history_.begin());
                }
            }
            fuel_start_val_ = fuel_val;
            fuel_last_lap_ = current_lap;
        } else if (fuel_start_val_ < 0.0 && fuel_val > 0.5) {
            fuel_start_val_ = fuel_val;
        }

        double avg_fuel = fuel_history_.empty() ? 2.2 : (std::accumulate(fuel_history_.begin(), fuel_history_.end(), 0.0) / static_cast<double>(fuel_history_.size()));
        double fuel_laps = (fuel_val > 0.0 && avg_fuel > 0.05) ? std::round((fuel_val / avg_fuel) * 10.0) / 10.0 : 0.0;

        int rpm = static_cast<int>(std::round(rpm_raw));
        std::string gear_str = (gear_raw == -1) ? "R" : ((gear_raw == 0) ? "N" : std::to_string(gear_raw));
    bool in_pausa = (rpm <= 100);
    int idle_rpm = static_cast<int>(max_rpm_ * 0.28);
    int shift_rpm = static_cast<int>(max_rpm_ * 0.770);
    int led_pct = 0;
    uint16_t led_bits = 0;
    bool in_fuorigiri = false;

    if (!in_pausa && max_rpm_ > idle_rpm && rpm >= idle_rpm) {
        double ratio_rpm = std::max(0.0, (rpm - idle_rpm) / static_cast<double>(std::max(1, shift_rpm - idle_rpm)));
        led_pct = std::clamp(static_cast<int>(std::round(ratio_rpm * 100.0)), 1, 100);
        in_fuorigiri = (rpm >= shift_rpm);
        if (in_fuorigiri) {
            bool lampeggio = (static_cast<int>(tempo * 16.0) % 2 == 0);
            led_bits = lampeggio ? 0x7FFF : 0;
            led_pct = lampeggio ? 100 : 0;
        } else {
            int num_leds = static_cast<int>(std::round((led_pct / 100.0) * 15.0));
            led_bits = (num_leds > 0) ? static_cast<uint16_t>((1 << num_leds) - 1) : 0;
        }
    }

    double bat_raw = rf2_json_num(player_json, "batteryChargeFraction", 0.0);
    if (bat_raw <= 0.0 && bat_addr_ != 0) {
        double b_mem = 0.0;
        if (read_proc_mem(pid_, bat_addr_, &b_mem, 8) && b_mem >= 0.0 && b_mem <= 1.001) {
            bat_raw = b_mem;
        } else {
            bat_addr_ = 0;
        }
    }
    double ers_pct = (bat_raw > 0.0 && bat_raw <= 1.0) ? std::round(bat_raw * 1000.0) / 10.0
    : ((bat_raw > 1.0 && bat_raw <= 100.0) ? std::round(bat_raw * 10.0) / 10.0 : 0.0);

    int m_state = static_cast<int>(rf2_json_num(player_json, "electricBoostMotorState", 0.0));
    int ers_active = ((m_state == 1 || m_state == 2) && rf2_json_num(player_json, "electricBoostMotorTorque", 1.0) > 0.0) ? 1 : 0;
    int ers_charging = (m_state == 3) ? 1 : 0;
    int ers_mod = ers_active ? 3 : (ers_pct > 0.0 ? 1 : 0);

    if (prev_ers_ < 0.0) prev_ers_ = ers_pct;
    if (ers_pct > 0.0 && ers_active == 0 && (ers_pct < prev_ers_ - 0.008)) {
        ers_active = 1;
        ers_mod = 3;
    } else if (ers_pct > 0.0 && ers_charging == 0 && (ers_pct > prev_ers_ + 0.008)) {
        ers_charging = 1;
    }
    prev_ers_ = ers_pct;

    int tc_rf2 = std::max(0, static_cast<int>(rf2_json_num(player_json, "tractionControl", 0.0)));
    int abs_rf2 = std::max(0, static_cast<int>(rf2_json_num(player_json, "antiLockBrakes", 0.0)));
    double bb_raw = rf2_json_num(player_json, "frontBrakeBias", 0.0);
    double bb_rf2 = (bb_raw >= 0.2 && bb_raw <= 0.9) ? std::round(bb_raw * 1000.0) / 10.0
    : ((bb_raw >= 20.0 && bb_raw <= 90.0) ? std::round(bb_raw * 10.0) / 10.0 : 56.0);
    int eng_t = (rpm > 1200) ? 92 : 25;

    DashState snapshot;
    {
        std::lock_guard<std::mutex> lk(dash_mtx);
        dash_state.sim = is_lmu_ ? "Le Mans Ultimate (RAM)" : "rFactor 2";
        dash_state.tc = tc_rf2;
        dash_state.abs = abs_rf2;
        dash_state.bias = bb_rf2;
        dash_state.brake_bias = bb_rf2;
        dash_state.drs = (rf2_json_num(player_json, "rearFlapActivated", 0.0) > 0.5) ? 1 : 0;
        dash_state.gear = gear_str;
        dash_state.speed = speed_kmh;
        dash_state.rpm = rpm;
        dash_state.max_rpm = max_rpm_;
        dash_state.led_pct = led_pct;
        dash_state.fuel = fuel_val;
        dash_state.fuel_laps = fuel_laps;
        dash_state.tyre_fl = core_c.at(0);
        dash_state.tyre_fr = core_c.at(1);
        dash_state.tyre_rl = core_c.at(2);
        dash_state.tyre_rr = core_c.at(3);
        dash_state.has_imo = true;
        dash_state.tyre_fl_imo = imo_c.at(0);
        dash_state.tyre_fr_imo = imo_c.at(1);
        dash_state.tyre_rl_imo = imo_c.at(2);
        dash_state.tyre_rr_imo = imo_c.at(3);
        dash_state.tyre_press = press_psi;
        dash_state.tyre_wear = wear_rem;
        dash_state.cur_lap = cur_lap_time;
        dash_state.last_lap = last_lap_time;
        dash_state.best_lap = best_lap_time;
        dash_state.lap = current_lap;
        dash_state.pos = pos;
        dash_state.lap_dist = std::min(lap_dist, static_cast<double>(track_len_m));
        dash_state.lap_progress = dash_state.lap_dist / static_cast<double>(std::max(1, track_len_m));
        dash_state.in_pit = (in_gar_now || pitting);
        dash_state.lap_valid = true;
        dash_state.engine_temp = eng_t;
        dash_state.ers = std::round(ers_pct * 10.0) / 10.0;
        dash_state.ers_active = ers_active;
        dash_state.ers_charging = ers_charging;
        dash_state.ers_mode = ers_mod;
        dash_state.packets += 1;
        dash_state.last_ts = tempo;

        hz_counter_ += 1;
        if (hz_timer_ <= 0.0) hz_timer_ = tempo;
        if (tempo - hz_timer_ >= 1.0) {
            dash_state.hz = hz_counter_ / (tempo - hz_timer_);
            hz_counter_ = 0;
            hz_timer_ = tempo;
        }
        snapshot = dash_state;
    }

    auto u8 = [](double v) -> uint8_t {
        return static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(v)), 0, 255));
    };

    double distanza_giro = std::min(lap_dist, static_cast<double>(track_len_m));
    double lap_progress = distanza_giro / static_cast<double>(std::max(1, track_len_m));
    uint8_t settore = (lap_progress < 0.333) ? 0 : ((lap_progress < 0.666) ? 1 : 2);
    float distanza_tot = static_cast<float>(((current_lap - 1) * track_len_m) + distanza_giro);

    frame_id_ = (frame_id_ + 1) & 0xFFFFFFFF;
    std::vector<std::vector<uint8_t>> pkts;

    f1udp::PacketCarTelemetryData p6{};
    p6.m_header.m_packetId = 6;
    p6.m_header.m_sessionTime = session_time;
    p6.m_header.m_frameIdentifier = frame_id_;
    p6.m_carTelemetryData.m_speed = static_cast<uint16_t>(speed_kmh);
    p6.m_carTelemetryData.m_throttle = 1.0f;
    p6.m_carTelemetryData.m_gear = static_cast<int8_t>((rpm > 0) ? gear_raw : (bat_addr_ != 0 ? 1 : 0));
    p6.m_carTelemetryData.m_engineRPM = static_cast<uint16_t>((rpm > 0) ? rpm : (bat_addr_ != 0 ? 1800 : 0));
    p6.m_carTelemetryData.m_revLightsPercent = static_cast<uint8_t>(led_pct);
    p6.m_carTelemetryData.m_revLightsBitValue = led_bits;
    p6.m_carTelemetryData.m_tyresSurfaceTemperature = {u8(surf_avg_c.at(2)), u8(surf_avg_c.at(3)), u8(surf_avg_c.at(0)), u8(surf_avg_c.at(1))};
    p6.m_carTelemetryData.m_tyresInnerTemperature = {u8(core_c.at(2)), u8(core_c.at(3)), u8(core_c.at(0)), u8(core_c.at(1))};
    p6.m_carTelemetryData.m_engineTemperature = static_cast<uint16_t>(std::clamp(eng_t, 0, 250));
    pkts.push_back(f1udp::to_bytes(p6));

    if (tempo - last_slow_ts_ >= 0.2) {
        last_slow_ts_ = tempo;

        f1udp::PacketMotionData p0{};
        p0.m_header.m_packetId = 0;
        p0.m_header.m_sessionTime = session_time;
        p0.m_header.m_frameIdentifier = frame_id_;

        f1udp::PacketSessionData p1{};
        p1.m_header.m_packetId = 1;
        p1.m_header.m_sessionTime = session_time;
        p1.m_header.m_frameIdentifier = frame_id_;
        p1.m_trackTemperature = static_cast<int8_t>(track_temp);
        p1.m_airTemperature = static_cast<int8_t>(air_temp);
        p1.m_trackLength = static_cast<uint16_t>(std::min(65535, track_len_m));
        p1.m_sessionType = 10;
        p1.m_formula = 0;

        f1udp::PacketCarStatusData p7{};
        p7.m_header.m_packetId = 7;
        p7.m_header.m_sessionTime = session_time;
        p7.m_header.m_frameIdentifier = frame_id_;
        p7.m_carStatusData.m_tractionControl = (tc_rf2 <= 0) ? 0 : (tc_rf2 <= 3 ? 1 : 2);
        p7.m_carStatusData.m_antiLockBrakes = (abs_rf2 > 0) ? 1 : 0;
        p7.m_carStatusData.m_fuelMix = 1;
        p7.m_carStatusData.m_frontBrakeBias = static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(bb_rf2)), 20, 90));
        p7.m_carStatusData.m_fuelInTank = static_cast<float>(fuel_val > 0.1 ? fuel_val : 45.0);
        p7.m_carStatusData.m_fuelCapacity = 100.0f;
        p7.m_carStatusData.m_fuelRemainingLaps = static_cast<float>(fuel_laps > 0.1 ? fuel_laps : 15.0);
        p7.m_carStatusData.m_maxRPM = static_cast<uint16_t>(std::max(6000, shift_rpm));
        p7.m_carStatusData.m_idleRPM = static_cast<uint16_t>(std::max(1000, idle_rpm));
        p7.m_carStatusData.m_maxGears = 8;
        p7.m_carStatusData.m_tyresWear = {
            u8(100.0 - wear_rem.at(2)), u8(100.0 - wear_rem.at(3)),
            u8(100.0 - wear_rem.at(0)), u8(100.0 - wear_rem.at(1))
        };
        p7.m_carStatusData.m_vehicleFiaFlags = in_fuorigiri ? ((static_cast<int>(tempo * 20.0) % 2 == 0) ? 2 : 4) : 0;
        p7.m_carStatusData.m_ersStoreEnergy = static_cast<float>(std::clamp((ers_pct / 100.0) * 4000000.0, 0.0, 4000000.0));
        p7.m_carStatusData.m_ersDeployMode = static_cast<uint8_t>(ers_mod);

        pkts.push_back(f1udp::to_bytes(p0));
        pkts.push_back(f1udp::to_bytes(p1));
        if (distanza_giro > 0.0 || cur_lap_time > 0.0) {
            f1udp::PacketLapData p2{};
            p2.m_header.m_packetId = 2;
            p2.m_header.m_sessionTime = session_time;
            p2.m_header.m_frameIdentifier = frame_id_;
            float ll_f = static_cast<float>(last_lap_time);
            float cl_f = static_cast<float>(cur_lap_time);
            uint16_t s1_u = static_cast<uint16_t>(std::clamp(static_cast<int>(std::round(s1_sec * 1000.0)), 0, 65535));
            uint16_t s2_u = static_cast<uint16_t>(std::clamp(static_cast<int>(std::round(s2_sec * 1000.0)), 0, 65535));
            float bl_f = static_cast<float>(best_lap_time);
            float dg_f = static_cast<float>(distanza_giro);
            std::memcpy(p2.m_payload.data() + 0, &ll_f, 4);
            std::memcpy(p2.m_payload.data() + 4, &cl_f, 4);
            std::memcpy(p2.m_payload.data() + 8, &s1_u, 2);
            std::memcpy(p2.m_payload.data() + 10, &s2_u, 2);
            std::memcpy(p2.m_payload.data() + 12, &bl_f, 4);
            std::memcpy(p2.m_payload.data() + 24, &dg_f, 4);
            std::memcpy(p2.m_payload.data() + 28, &distanza_tot, 4);
            p2.m_payload.at(34) = static_cast<uint8_t>(pos);
            p2.m_payload.at(35) = static_cast<uint8_t>(current_lap);
            p2.m_payload.at(37) = settore;
            p2.m_payload.at(43) = 2;
            p2.m_payload.at(44) = 4;
            p2.m_payload.at(45) = 2;
            pkts.push_back(f1udp::to_bytes(p2));
        }
        pkts.push_back(f1udp::to_bytes(p7));
    }

    router.send_frame(out_sock, ip_display, porta_display, snapshot, pkts);
                         }

} // namespace osw
