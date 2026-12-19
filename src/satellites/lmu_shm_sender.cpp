#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "osw/satellite_packets.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>

namespace {

constexpr std::size_t kLmuShmSize = 327680;

class WinSharedMem {
public:
    WinSharedMem() = default;
    ~WinSharedMem() { close(); }

    WinSharedMem(const WinSharedMem&) = delete;
    WinSharedMem& operator=(const WinSharedMem&) = delete;

    bool open(const wchar_t* name, std::size_t size) {
        if (view_ != nullptr) return true;
        handle_ = ::OpenFileMappingW(FILE_MAP_READ, FALSE, name);
        if (handle_ == nullptr) return false;
        view_ = ::MapViewOfFile(handle_, FILE_MAP_READ, 0, 0, size);
        if (view_ == nullptr) {
            ::CloseHandle(handle_);
            handle_ = nullptr;
            return false;
        }
        size_ = size;
        return true;
    }

    void close() noexcept {
        if (view_ != nullptr) {
            ::UnmapViewOfFile(view_);
            view_ = nullptr;
        }
        if (handle_ != nullptr) {
            ::CloseHandle(handle_);
            handle_ = nullptr;
        }
        size_ = 0;
    }

    [[nodiscard]] std::span<const std::byte> bytes() const noexcept {
        if (view_ == nullptr) return {};
        return {static_cast<const std::byte*>(view_), size_};
    }

private:
    HANDLE handle_{nullptr};
    void* view_{nullptr};
    std::size_t size_{0};
};

template <typename T>
[[nodiscard]] T read_at(std::span<const std::byte> buf, std::size_t offset, T fallback = T{}) noexcept {
    if (offset + sizeof(T) > buf.size()) return fallback;
    T val{};
    std::memcpy(&val, buf.data() + offset, sizeof(T));
    return val;
}

[[nodiscard]] double round1(double v) noexcept {
    return std::round(v * 10.0) / 10.0;
}

[[nodiscard]] std::optional<int> extract_setup_value(std::string_view json, std::span<const std::string_view> keys) {
    for (std::string_view key : keys) {
        std::size_t pos = json.find(key);
        if (pos == std::string_view::npos) continue;
        std::string_view sub = json.substr(pos, std::min<std::size_t>(256, json.size() - pos));
        std::size_t vpos = sub.find("\"value\":");
        if (vpos == std::string_view::npos) continue;
        vpos += 8;
        while (vpos < sub.size() && (sub[vpos] == ' ' || sub[vpos] == '"')) {
            ++vpos;
        }
        double parsed = 0.0;
        auto [ptr, ec] = std::from_chars(sub.data() + vpos, sub.data() + sub.size(), parsed);
        if (ec == std::errc()) {
            return static_cast<int>(std::lround(parsed));
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::string fetch_lmu_setup_json() {
    SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) return {};

    DWORD timeout_ms = 350;
    ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));
    ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout_ms), sizeof(timeout_ms));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(6397);
    ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    std::string response;
    if (::connect(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0) {
        constexpr std::string_view req =
            "GET /rest/garage/UIScreen/CarSetupOverview HTTP/1.1\r\n"
            "Host: 127.0.0.1:6397\r\n"
            "Connection: close\r\n\r\n";
        ::send(s, req.data(), static_cast<int>(req.size()), 0);

        std::array<char, 2048> chunk{};
        while (true) {
            int r = ::recv(s, chunk.data(), static_cast<int>(chunk.size()), 0);
            if (r <= 0) break;
            response.append(chunk.data(), static_cast<std::size_t>(r));
            if (response.size() > 65536) break;
        }
    }
    ::closesocket(s);
    return response;
}

struct CalibratedOffsets {
    bool done{false};
    int tc{-42};
    int abs{-40};
    int map{-38};
};

void auto_calibrate_offsets(std::span<const std::byte> raw, std::size_t idx, CalibratedOffsets& cal) {
    if (cal.done) return;
    std::string json = fetch_lmu_setup_json();
    if (json.empty()) return;

    constexpr std::array<std::string_view, 2> tc_keys{"VM_TRACTIONCONTROLMAP", "VM_TRACTION_CONTROL"};
    constexpr std::array<std::string_view, 2> abs_keys{"VM_ANTILOCKBRAKESYSTEMMAP", "VM_ANTILOCK_BRAKES"};
    constexpr std::array<std::string_view, 3> map_keys{"VM_ENGINEMAP", "VM_ENGINE_MAP", "VM_FUEL_MIXTURE"};

    if (auto exp_tc = extract_setup_value(json, tc_keys); exp_tc.has_value()) {
        if (static_cast<int>(read_at<uint8_t>(raw, idx + cal.tc)) != *exp_tc) {
            for (int cand = -80; cand <= -16; cand += 2) {
                if (static_cast<int>(read_at<uint8_t>(raw, idx + cand)) == *exp_tc) {
                    cal.tc = cand;
                    break;
                }
            }
        }
    }

    if (auto exp_abs = extract_setup_value(json, abs_keys); exp_abs.has_value()) {
        if (static_cast<int>(read_at<uint8_t>(raw, idx + cal.abs)) != *exp_abs) {
            for (int cand = -80; cand <= -16; cand += 2) {
                if (cand != cal.tc && static_cast<int>(read_at<uint8_t>(raw, idx + cand)) == *exp_abs) {
                    cal.abs = cand;
                    break;
                }
            }
        }
    }

    if (auto exp_map = extract_setup_value(json, map_keys); exp_map.has_value()) {
        if (static_cast<int>(read_at<uint8_t>(raw, idx + cal.map)) != *exp_map) {
            for (int cand = -80; cand <= -16; cand += 2) {
                if (cand != cal.tc && cand != cal.abs &&
                    static_cast<int>(read_at<uint8_t>(raw, idx + cand)) == *exp_map) {
                    cal.map = cand;
                    break;
                }
            }
        }
    }

    cal.done = true;
}

[[nodiscard]] std::optional<std::size_t> find_player_idx(std::span<const std::byte> raw) noexcept {
    for (std::size_t idx = 129000; idx < 326000 && idx < raw.size(); idx += 4) {
        const double max_rpm = read_at<double>(raw, idx - 264, 0.0);
        if (max_rpm >= 4000.0 && max_rpm <= 22000.0) {
            const int32_t gear = read_at<int32_t>(raw, idx - 444, -99);
            const double rpm = read_at<double>(raw, idx - 440, -1.0);
            const double water_t = read_at<double>(raw, idx - 432, -1.0);
            if (gear >= -1 && gear <= 8 &&
                rpm >= 0.0 && rpm <= 22500.0 &&
                water_t >= 15.0 && water_t <= 180.0) {
                return idx;
            }
        }
    }
    return std::nullopt;
}

} // namespace

int main() {
    WSADATA wsa{};
    if (::WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return 1;
    }

    SOCKET sock = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) {
        ::WSACleanup();
        return 1;
    }

    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(9009);
    ::inet_pton(AF_INET, "127.0.0.1", &dest.sin_addr);

    WinSharedMem shm;
    CalibratedOffsets cal{};
    const std::filesystem::path stop_flag{"C:\\osw_shm\\stop.flag"};

    while (true) {
        std::error_code ec;
        if (std::filesystem::exists(stop_flag, ec)) {
            break;
        }

        if (!shm.open(L"LMU_Data", kLmuShmSize)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            continue;
        }

        const auto raw = shm.bytes();
        const auto idx_opt = find_player_idx(raw);
        if (!idx_opt.has_value()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            continue;
        }

        const std::size_t idx = *idx_opt;
        const std::size_t base = idx - 796;

        const int32_t lap_num = read_at<int32_t>(raw, base + 24, 0);
        const double vx = read_at<double>(raw, base + 192, 0.0);
        const double vy = read_at<double>(raw, base + 200, 0.0);
        const double vz = read_at<double>(raw, base + 208, 0.0);
        const double speed_kmh = std::sqrt(vx * vx + vy * vy + vz * vz) * 3.6;

        const int32_t gear = read_at<int32_t>(raw, idx - 444, 0);
        const double rpm = read_at<double>(raw, idx - 440, 0.0);
        const double water_t = read_at<double>(raw, idx - 432, 90.0);
        const double fuel = read_at<double>(raw, idx - 272, 0.0);
        const double max_rpm = read_at<double>(raw, idx - 264, 8500.0);
        const double fuel_cap = read_at<double>(raw, idx - 184, 0.0);
        const uint8_t flap_act = read_at<uint8_t>(raw, idx - 179, 0);
        const uint8_t flap_leg = read_at<uint8_t>(raw, idx - 178, 0);
        const double rear_bias = read_at<double>(raw, idx - 132, 0.0);
        const double bat_frac = read_at<double>(raw, idx - 92, 0.0);
        const double boost_tq = read_at<double>(raw, idx - 84, 0.0);

        auto_calibrate_offsets(raw, idx, cal);

        uint8_t boost_state = read_at<uint8_t>(raw, idx - 44, 0);
        const uint8_t tc_val = read_at<uint8_t>(raw, idx + cal.tc, 0);
        const uint8_t abs_val = read_at<uint8_t>(raw, idx + cal.abs, 0);
        const uint8_t map_val = read_at<uint8_t>(raw, idx + cal.map, 0);
        if (boost_state == 0 && map_val > 0) {
            boost_state = static_cast<uint8_t>(10 + map_val);
        }

        const float soc_pct = read_at<float>(raw, idx - 20, 0.0f);
        const float virt_en = read_at<float>(raw, idx - 16, 0.0f);

        const int8_t yellow_state = read_at<int8_t>(raw, 1761, 0);
        const int8_t sec_f0 = read_at<int8_t>(raw, 1762, 0);
        const int8_t sec_f1 = read_at<int8_t>(raw, 1763, 0);
        const int8_t sec_f2 = read_at<int8_t>(raw, 1764, 0);

        constexpr std::size_t v0 = 2192;
        const double lap_dist = read_at<double>(raw, v0 + 108, 0.0);
        const double best_lap = read_at<double>(raw, v0 + 148, 0.0);
        const double last_lap = read_at<double>(raw, v0 + 156, 0.0);
        const uint8_t place = read_at<uint8_t>(raw, v0 + 204, 0);

        osw::sat::LmuShmPacket pkt{};
        pkt.gear = gear;
        pkt.rpm = rpm;
        pkt.max_rpm = max_rpm;
        pkt.speed_kmh = speed_kmh;
        pkt.water_temp = water_t;
        pkt.fuel = fuel;
        pkt.fuel_cap = fuel_cap;
        pkt.rear_bias = rear_bias;
        pkt.bat_frac = bat_frac;
        pkt.boost_tq = boost_tq;
        pkt.boost_state = boost_state;
        pkt.tc_val = tc_val;
        pkt.abs_val = abs_val;
        pkt.yellow_state = yellow_state;
        pkt.max_sector_flag = std::max({sec_f0, sec_f1, sec_f2});
        pkt.place = place;
        pkt.lap_dist = lap_dist;
        pkt.best_lap = best_lap;
        pkt.last_lap = last_lap;
        pkt.soc_pct = soc_pct;
        pkt.virt_energy = virt_en;
        pkt.lap_num = static_cast<uint8_t>(std::clamp(lap_num + 1, 1, 255));
        pkt.flap_act = flap_act;
        pkt.flap_leg = flap_leg;

        constexpr std::array<std::size_t, 4> wheel_offsets{976, 1236, 1496, 1756};
        for (std::size_t w = 0; w < 4; ++w) {
            const std::size_t t_off = wheel_offsets[w];
            const double press_kpa = read_at<double>(raw, base + t_off - 8, 0.0);
            const double t_l = read_at<double>(raw, base + t_off, 0.0);
            const double t_c = read_at<double>(raw, base + t_off + 8, 0.0);
            const double t_r = read_at<double>(raw, base + t_off + 16, 0.0);
            const double wear = read_at<double>(raw, base + t_off + 24, 1.0);
            const double bt_k = read_at<double>(raw, base + t_off - 16, 0.0);

            const double t_in = (w == 0 || w == 2) ? t_r : t_l;
            const double t_mid = t_c;
            const double t_out = (w == 0 || w == 2) ? t_l : t_r;

            pkt.wheels[w].press_psi = (press_kpa >= 20.0 && press_kpa <= 400.0)
                ? static_cast<float>(round1(press_kpa * 0.1450377)) : 0.0f;
            pkt.wheels[w].temp_in = (t_in >= 250.0 && t_in <= 450.0)
                ? static_cast<float>(round1(t_in - 273.15)) : 28.0f;
            pkt.wheels[w].temp_mid = (t_mid >= 250.0 && t_mid <= 450.0)
                ? static_cast<float>(round1(t_mid - 273.15)) : 28.0f;
            pkt.wheels[w].temp_out = (t_out >= 250.0 && t_out <= 450.0)
                ? static_cast<float>(round1(t_out - 273.15)) : 28.0f;
            pkt.wheels[w].life_pct = (wear >= 0.0 && wear <= 1.01)
                ? static_cast<float>(round1(std::clamp(wear * 100.0, 0.0, 100.0))) : 100.0f;

            pkt.brake_temp[w] = (bt_k >= 250.0 && bt_k <= 1800.0)
                ? static_cast<float>(round1(bt_k - 273.15)) : 0.0f;
        }

        const double u_thr = read_at<double>(raw, idx - 408, 0.0);
        const double u_brk = read_at<double>(raw, idx - 400, 0.0);
        const double u_clt = read_at<double>(raw, idx - 384, 0.0);

        const double f_thr = read_at<double>(raw, idx - 376, 0.0);
        const double f_brk = read_at<double>(raw, idx - 368, 0.0);
        const double f_clt = read_at<double>(raw, idx - 352, 0.0);

        auto norm_pedal = [](double u, double f) noexcept -> float {
            const double vu = (u >= -0.05 && u <= 1.05) ? u : 0.0;
            const double vf = (f >= -0.05 && f <= 1.05) ? f : 0.0;
            const double best = std::max(vu, vf);
            return static_cast<float>(round1(std::clamp(best * 100.0, 0.0, 100.0)));
        };

        pkt.throttle_pct = norm_pedal(u_thr, f_thr);
        pkt.brake_pct = norm_pedal(u_brk, f_brk);
        pkt.clutch_pct = norm_pedal(u_clt, f_clt);

        ::sendto(
            sock,
            reinterpret_cast<const char*>(&pkt),
            static_cast<int>(sizeof(pkt)),
            0,
            reinterpret_cast<const sockaddr*>(&dest),
            sizeof(dest)
        );

        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    ::closesocket(sock);
    ::WSACleanup();
    return 0;
}
