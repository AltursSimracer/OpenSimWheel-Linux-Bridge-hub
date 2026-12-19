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
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <span>
#include <thread>

namespace {

// Mappa offset Shared Memory Assetto Corsa Competizione
namespace acc_offset {
    // acpmf_physics (712 byte)
    constexpr std::size_t kFuel        = 12;
    constexpr std::size_t kGear        = 16;
    constexpr std::size_t kRpm         = 20;
    constexpr std::size_t kSpeedKmh    = 28;
    constexpr std::size_t kTc          = 96;
    constexpr std::size_t kTyrePress   = 100; // 4 float (FL, FR, RL, RR)
    constexpr std::size_t kAbs         = 136;
    constexpr std::size_t kTyreWear    = 148; // 4 float
    constexpr std::size_t kTyreTemp    = 164; // 4 float
    constexpr std::size_t kBrakeBias   = 276;
    constexpr std::size_t kWaterTemp   = 360;
    constexpr std::size_t kTyreTempIn  = 368; // 4 float
    constexpr std::size_t kTyreTempMid = 384; // 4 float
    constexpr std::size_t kTyreTempOut = 400; // 4 float
    constexpr std::size_t kBrakeTemp   = 416; // 4 float

    // acpmf_static (712 byte)
    constexpr std::size_t kMaxRpmStart = 140;
    constexpr std::size_t kMaxRpmEnd   = 220;

    // acpmf_graphics (1588 byte)
    constexpr std::size_t kGfxTc       = 1272;
    constexpr std::size_t kGfxAbs      = 1280;
} // namespace acc_offset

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

[[nodiscard]] float clean_float(float v, float fallback = 0.0f) noexcept {
    return std::isfinite(v) ? v : fallback;
}

[[nodiscard]] int32_t detect_max_rpm(std::span<const std::byte> static_buf) noexcept {
    for (std::size_t off = acc_offset::kMaxRpmStart; off < acc_offset::kMaxRpmEnd; off += 4) {
        const int32_t cand = read_at<int32_t>(static_buf, off, 0);
        if (cand >= 5500 && cand <= 15000) return cand;
    }
    return 8500;
}

} // namespace

int main() {
    WSADATA wsa{};
    if (::WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 1;

    SOCKET sock = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) {
        ::WSACleanup();
        return 1;
    }

    sockaddr_in target{};
    target.sin_family = AF_INET;
    target.sin_port = htons(9001);
    ::inet_pton(AF_INET, "127.0.0.1", &target.sin_addr);

    WinSharedMem shm_phys, shm_stat, shm_gfx;
    constexpr std::array<const wchar_t*, 2> phys_names{L"Local\\acpmf_physics", L"acpmf_physics"};
    constexpr std::array<const wchar_t*, 2> stat_names{L"Local\\acpmf_static", L"acpmf_static"};
    constexpr std::array<const wchar_t*, 2> gfx_names{L"Local\\acpmf_graphics", L"acpmf_graphics"};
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

        const auto phys = shm_phys.bytes();
        const auto stat = shm_stat.bytes();

        osw::sat::AccShmPacket pkt{};
        pkt.rpms       = read_at<int32_t>(phys, acc_offset::kRpm, 0);
        pkt.max_rpm    = detect_max_rpm(stat);
        pkt.gear       = read_at<int32_t>(phys, acc_offset::kGear, 0);
        pkt.speed_kmh  = clean_float(read_at<float>(phys, acc_offset::kSpeedKmh, 0.0f));
        pkt.fuel       = clean_float(read_at<float>(phys, acc_offset::kFuel, 0.0f));
        pkt.brake_bias = clean_float(read_at<float>(phys, acc_offset::kBrakeBias, 0.0f));
        pkt.water_temp = clean_float(read_at<float>(phys, acc_offset::kWaterTemp, 90.0f), 90.0f);

        pkt.tc_level  = static_cast<int32_t>(std::lround(clean_float(read_at<float>(phys, acc_offset::kTc, 0.0f))));
        pkt.abs_level = static_cast<int32_t>(std::lround(clean_float(read_at<float>(phys, acc_offset::kAbs, 0.0f))));

        if (shm_gfx.is_open()) {
            const auto gfx = shm_gfx.bytes();
            const int32_t g_tc  = read_at<int32_t>(gfx, acc_offset::kGfxTc, -1);
            const int32_t g_abs = read_at<int32_t>(gfx, acc_offset::kGfxAbs, -1);
            if (g_tc >= 0 && g_tc <= 15)   pkt.tc_level  = g_tc;
            if (g_abs >= 0 && g_abs <= 15) pkt.abs_level = g_abs;
        }

        for (std::size_t i = 0; i < 4; ++i) {
            const std::size_t stride = i * sizeof(float);
            pkt.tyre_press[i] = clean_float(read_at<float>(phys, acc_offset::kTyrePress + stride, 0.0f));
            pkt.tyre_wear[i]  = clean_float(read_at<float>(phys, acc_offset::kTyreWear + stride, 100.0f), 100.0f);
            pkt.tyre_temp[i]  = clean_float(read_at<float>(phys, acc_offset::kTyreTemp + stride, 75.0f), 75.0f);
            pkt.brake_temp[i] = clean_float(read_at<float>(phys, acc_offset::kBrakeTemp + stride, 350.0f), 350.0f);

            pkt.tyre_imo[i * 3 + 0] = clean_float(read_at<float>(phys, acc_offset::kTyreTempIn + stride, 75.0f), 75.0f);
            pkt.tyre_imo[i * 3 + 1] = clean_float(read_at<float>(phys, acc_offset::kTyreTempMid + stride, 75.0f), 75.0f);
            pkt.tyre_imo[i * 3 + 2] = clean_float(read_at<float>(phys, acc_offset::kTyreTempOut + stride, 75.0f), 75.0f);
        }

        ::sendto(
            sock,
            reinterpret_cast<const char*>(&pkt),
            static_cast<int>(sizeof(pkt)),
            0,
            reinterpret_cast<const sockaddr*>(&target),
            sizeof(target)
        );

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    ::closesocket(sock);
    ::WSACleanup();
    return 0;
}
