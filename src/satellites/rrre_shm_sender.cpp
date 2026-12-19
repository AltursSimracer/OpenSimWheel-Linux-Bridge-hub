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
#include <numbers>
#include <span>
#include <thread>

namespace {

constexpr std::size_t kR3eShmSize = 40960;

class WinSharedMem {
public:
    WinSharedMem() = default;
    ~WinSharedMem() { close(); }

    bool open(std::span<const wchar_t* const> names, std::size_t size) {
        if (view_ != nullptr) return true;
        for (const wchar_t* name : names) {
            handle_ = ::OpenFileMappingW(FILE_MAP_READ, FALSE, name);
            if (handle_ != nullptr) {
                view_ = ::MapViewOfFile(handle_, FILE_MAP_READ, 0, 0, size);
                if (view_ != nullptr) { size_ = size; return true; }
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
        return view_ ? std::span<const std::byte>{static_cast<const std::byte*>(view_), size_} : std::span<const std::byte>{};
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

int main() {
    WSADATA wsa{};
    if (::WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return 1;

    SOCKET sock = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCKET) { ::WSACleanup(); return 1; }

    sockaddr_in target{};
    target.sin_family = AF_INET;
    target.sin_port = htons(9007);
    ::inet_pton(AF_INET, "127.0.0.1", &target.sin_addr);

    WinSharedMem shm;
    constexpr std::array<const wchar_t*, 2> names{L"Local\\$R3E", L"$R3E"};
    const std::filesystem::path stop_flag{"C:\\osw_shm\\stop.flag"};
    constexpr float kRadToRpm = 30.0f / std::numbers::pi_v<float>;

    while (true) {
        std::error_code ec;
        if (std::filesystem::exists(stop_flag, ec)) break;

        if (!shm.open(names, kR3eShmSize)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            continue;
        }

        const auto b = shm.bytes();
        osw::sat::R3eSmPacket pkt{};

        // Offset standard R3E shared memory (r3e_shared)
        pkt.pos = read_at<int32_t>(b, 200, 0);
        pkt.current_lap = read_at<int32_t>(b, 240, 0);
        pkt.lap_progress = clean_f(read_at<float>(b, 248, 0.0f));
        pkt.curr_lap_s = clean_f(read_at<float>(b, 272, 0.0f));
        pkt.best_lap_s = clean_f(read_at<float>(b, 276, 0.0f));
        pkt.last_lap_s = clean_f(read_at<float>(b, 280, 0.0f));

        const float speed_ms = clean_f(read_at<float>(b, 1392, 0.0f));
        pkt.speed_f = speed_ms * 3.6f;

        const float eng_rps = clean_f(read_at<float>(b, 1396, 0.0f));
        const float max_rps = clean_f(read_at<float>(b, 1400, 0.0f));
        pkt.rpm = static_cast<int32_t>(std::lround(eng_rps * kRadToRpm));
        pkt.max_rpm = (max_rps > 10.0f) ? static_cast<int32_t>(std::lround(max_rps * kRadToRpm)) : 8500;

        pkt.gear_raw = read_at<int32_t>(b, 1408, 0);
        pkt.fuel_l = clean_f(read_at<float>(b, 1456, 0.0f));
        pkt.max_fuel_l = clean_f(read_at<float>(b, 1460, 0.0f));

        pkt.brake_bias = clean_f(read_at<float>(b, 1492, 0.0f));
        pkt.tc = read_at<int32_t>(b, 1500, 0);
        pkt.abs = read_at<int32_t>(b, 1504, 0);

        // Temperature gomme centro (C) e pressioni (kPa) + usura (0..1)
        pkt.t_fl = clean_f(read_at<float>(b, 1748, 75.0f), 75.0f);
        pkt.t_fr = clean_f(read_at<float>(b, 1760, 75.0f), 75.0f);
        pkt.t_rl = clean_f(read_at<float>(b, 1772, 75.0f), 75.0f);
        pkt.t_rr = clean_f(read_at<float>(b, 1784, 75.0f), 75.0f);

        for (std::size_t i = 0; i < 4; ++i) {
            pkt.wear[i] = clean_f(read_at<float>(b, 1712 + i * 4, 1.0f), 1.0f);
            pkt.press[i] = clean_f(read_at<float>(b, 1728 + i * 4, 0.0f), 0.0f);
        }

        const int32_t yellow = read_at<int32_t>(b, 560, 0);
        const int32_t blue = read_at<int32_t>(b, 576, 0);
        const int32_t checkered = read_at<int32_t>(b, 588, 0);
        const int32_t white = read_at<int32_t>(b, 592, 0);
        if (checkered > 0) pkt.flag_id = 5;
        else if (white > 0) pkt.flag_id = 4;
        else if (yellow > 0) pkt.flag_id = 2;
        else if (blue > 0) pkt.flag_id = 1;

        ::sendto(sock, reinterpret_cast<const char*>(&pkt), static_cast<int>(sizeof(pkt)), 0,
                 reinterpret_cast<const sockaddr*>(&target), sizeof(target));
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    ::closesocket(sock);
    ::WSACleanup();
    return 0;
}
