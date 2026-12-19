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
#include <string_view>
#include <thread>

namespace {

constexpr std::size_t kRf2ShmSize = 327680;

class WinSharedMem {
public:
    WinSharedMem() = default;
    ~WinSharedMem() { close(); }

    WinSharedMem(const WinSharedMem&) = delete;
    WinSharedMem& operator=(const WinSharedMem&) = delete;

    bool open(std::span<const wchar_t* const> names, std::size_t size) {
        if (view_ != nullptr) return true;
        for (const wchar_t* name : names) {
            handle_ = ::OpenFileMappingW(FILE_MAP_READ, FALSE, name);
            if (handle_ != nullptr) {
                view_ = ::MapViewOfFile(handle_, FILE_MAP_READ, 0, 0, size);
                if (view_ != nullptr) {
                    size_ = size;
                    return true;
                }
                ::CloseHandle(handle_);
                handle_ = nullptr;
            }
        }
        return false;
    }

    void close() noexcept {
        if (view_ != nullptr) { ::UnmapViewOfFile(view_); view_ = nullptr; }
        if (handle_ != nullptr) { ::CloseHandle(handle_); handle_ = nullptr; }
        size_ = 0;
    }

    [[nodiscard]] std::span<const std::byte> bytes() const noexcept {
        return view_ ? std::span<const std::byte>{static_cast<const std::byte*>(view_), size_}
                     : std::span<const std::byte>{};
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

int main(int argc, char** argv) {
    uint16_t port = 9009;
    if (argc >= 2) {
        std::string_view arg{argv[1]};
        uint16_t parsed = 0;
        if (auto [p, ec] = std::from_chars(arg.data(), arg.data() + arg.size(), parsed);
            ec == std::errc() && parsed > 0) {
            port = parsed;
        }
    }

    WSADATA wsa{};
    if (::WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 1;

    SOCKET sock = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) { ::WSACleanup(); return 1; }

    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(port);
    ::inet_pton(AF_INET, "127.0.0.1", &dest.sin_addr);

    WinSharedMem shm;
    constexpr std::array<const wchar_t*, 4> rf2_names{
        L"Local\\$rFactor2SMMP_Telemetry$",
        L"$rFactor2SMMP_Telemetry$",
        L"rF2_Data",
        L"Local\\rF2_Data"
    };
    const std::filesystem::path stop_flag{"C:\\osw_shm\\stop.flag"};

    while (true) {
        std::error_code ec;
        if (std::filesystem::exists(stop_flag, ec)) break;

        if (!shm.open(rf2_names, kRf2ShmSize)) {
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
        const double rear_bias = read_at<double>(raw, idx - 132, 0.0);
        const double bat_frac = read_at<double>(raw, idx - 92, 0.0);
        const double boost_tq = read_at<double>(raw, idx - 84, 0.0);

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
        pkt.boost_state = read_at<uint8_t>(raw, idx - 44, 0);
        pkt.tc_val = read_at<uint8_t>(raw, idx - 42, 0);
        pkt.abs_val = read_at<uint8_t>(raw, idx - 40, 0);
        pkt.lap_num = static_cast<uint8_t>(std::clamp(lap_num + 1, 1, 255));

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
            const double t_out = (w == 0 || w == 2) ? t_l : t_r;

            pkt.wheels[w].press_psi = (press_kpa >= 20.0 && press_kpa <= 400.0)
                ? static_cast<float>(round1(press_kpa * 0.1450377)) : 0.0f;
            pkt.wheels[w].temp_in = (t_in >= 250.0 && t_in <= 450.0)
                ? static_cast<float>(round1(t_in - 273.15)) : 28.0f;
            pkt.wheels[w].temp_mid = (t_c >= 250.0 && t_c <= 450.0)
                ? static_cast<float>(round1(t_c - 273.15)) : 28.0f;
            pkt.wheels[w].temp_out = (t_out >= 250.0 && t_out <= 450.0)
                ? static_cast<float>(round1(t_out - 273.15)) : 28.0f;
            pkt.wheels[w].life_pct = (wear >= 0.0 && wear <= 1.01)
                ? static_cast<float>(round1(std::clamp(wear * 100.0, 0.0, 100.0))) : 100.0f;
            pkt.brake_temp[w] = (bt_k >= 250.0 && bt_k <= 1800.0)
                ? static_cast<float>(round1(bt_k - 273.15)) : 0.0f;
        }

        const double f_thr = read_at<double>(raw, idx - 376, 0.0);
        const double f_brk = read_at<double>(raw, idx - 368, 0.0);
        const double f_clt = read_at<double>(raw, idx - 352, 0.0);
        pkt.throttle_pct = static_cast<float>(round1(std::clamp(f_thr * 100.0, 0.0, 100.0)));
        pkt.brake_pct    = static_cast<float>(round1(std::clamp(f_brk * 100.0, 0.0, 100.0)));
        pkt.clutch_pct   = static_cast<float>(round1(std::clamp(f_clt * 100.0, 0.0, 100.0)));

        ::sendto(sock, reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)), 0,
                 reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));

        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    ::closesocket(sock);
    ::WSACleanup();
    return 0;
}
