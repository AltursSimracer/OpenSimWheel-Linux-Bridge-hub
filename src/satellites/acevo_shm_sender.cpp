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

#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <span>
#include <string_view>
#include <thread>

namespace {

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

    [[nodiscard]] bool is_open() const noexcept { return view_ != nullptr; }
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

[[nodiscard]] float clean_f(float v, float fallback = 0.0f) noexcept {
    return std::isfinite(v) ? v : fallback;
}

} // namespace

int main(int argc, char** argv) {
    uint16_t port = 9005;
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

    sockaddr_in target{};
    target.sin_family = AF_INET;
    target.sin_port = htons(port);
    ::inet_pton(AF_INET, "127.0.0.1", &target.sin_addr);

    WinSharedMem shm_phys, shm_stat, shm_gfx;
    constexpr std::array<const wchar_t*, 4> phys_names{
        L"Local\\acevo_pmf_physics", L"acevo_pmf_physics",
        L"Local\\acpmf_physics", L"acpmf_physics"
    };
    constexpr std::array<const wchar_t*, 4> stat_names{
        L"Local\\acevo_pmf_static", L"acevo_pmf_static",
        L"Local\\acpmf_static", L"acpmf_static"
    };
    constexpr std::array<const wchar_t*, 4> gfx_names{
        L"Local\\acevo_pmf_graphics", L"acevo_pmf_graphics",
        L"Local\\acpmf_graphics", L"acpmf_graphics"
    };
    const std::filesystem::path stop_flag{"C:\\osw_shm\\stop.flag"};

    while (true) {
        std::error_code ec;
        if (std::filesystem::exists(stop_flag, ec)) break;

        if (!shm_phys.open(phys_names, 712) || !shm_stat.open(stat_names, 712)) {
            shm_phys.close();
            shm_stat.close();
            shm_gfx.close();
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            continue;
        }
        (void)shm_gfx.open(gfx_names, 1588);

        const auto p = shm_phys.bytes();
        const auto s = shm_stat.bytes();

        osw::sat::AcSmPacket pkt{};
        pkt.fuel_l      = clean_f(read_at<float>(p, 12, 0.0f));
        pkt.gear_raw    = read_at<int32_t>(p, 16, 0);
        pkt.rpm         = read_at<int32_t>(p, 20, 0);
        pkt.speed_f     = clean_f(read_at<float>(p, 28, 0.0f));
        pkt.tc          = static_cast<int32_t>(std::lround(clean_f(read_at<float>(p, 96, 0.0f))));
        pkt.abs         = static_cast<int32_t>(std::lround(clean_f(read_at<float>(p, 136, 0.0f))));
        pkt.kers_charge = clean_f(read_at<float>(p, 140, 0.0f));
        pkt.kers_input  = clean_f(read_at<float>(p, 144, 0.0f));
        pkt.brake_bias  = clean_f(read_at<float>(p, 276, 0.0f));
        pkt.air_t       = clean_f(read_at<float>(p, 352, 22.0f), 22.0f);
        pkt.track_t     = clean_f(read_at<float>(p, 356, 28.0f), 28.0f);

        pkt.t_fl = clean_f(read_at<float>(p, 164, 75.0f), 75.0f);
        pkt.t_fr = clean_f(read_at<float>(p, 168, 75.0f), 75.0f);
        pkt.t_rl = clean_f(read_at<float>(p, 172, 75.0f), 75.0f);
        pkt.t_rr = clean_f(read_at<float>(p, 176, 75.0f), 75.0f);

        for (std::size_t i = 0; i < 4; ++i) {
            pkt.press[i] = clean_f(read_at<float>(p, 100 + i * 4, 0.0f));
            pkt.wear[i]  = clean_f(read_at<float>(p, 148 + i * 4, 100.0f), 100.0f);
        }

        for (std::size_t off = 140; off < 220; off += 4) {
            const int32_t cand = read_at<int32_t>(s, off, 0);
            if (cand >= 5000 && cand <= 20000) {
                pkt.max_rpm = cand;
                break;
            }
        }
        const float max_f = clean_f(read_at<float>(s, 180, 0.0f));
        if (max_f > 5.0f && max_f <= 300.0f) pkt.max_fuel_l = max_f;

        if (shm_gfx.is_open()) {
            const auto g = shm_gfx.bytes();
            pkt.current_lap  = read_at<int32_t>(g, 140, 0);
            pkt.cur_lap_ms   = read_at<int32_t>(g, 144, 0);
            pkt.last_lap_ms  = read_at<int32_t>(g, 148, 0);
            pkt.best_lap_ms  = read_at<int32_t>(g, 152, 0);
            pkt.lap_progress = clean_f(read_at<float>(g, 248, 0.0f));
            pkt.pos          = read_at<int32_t>(g, 252, 0);
            pkt.flag_id      = read_at<int32_t>(g, 1172, 0);
        }

        ::sendto(sock, reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)), 0,
                 reinterpret_cast<const sockaddr*>(&target), sizeof(target));
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    ::closesocket(sock);
    ::WSACleanup();
    return 0;
}
