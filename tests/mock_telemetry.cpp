#include <algorithm>
#include "osw/satellite_packets.hpp"
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")
using sock_t = SOCKET;
#define INVALID_SOCK INVALID_SOCKET
#define CLOSE_SOCK closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using sock_t = int;
#define INVALID_SOCK (-1)
#define CLOSE_SOCK close
#endif

namespace {
std::atomic<bool> g_running{true};
void on_signal(int) { g_running.store(false); }

template <typename T>
void write_unaligned(uint8_t* ptr, std::size_t offset, T val) {
    std::memcpy(ptr + offset, &val, sizeof(T));
}
} // namespace

int main(int argc, char** argv) {
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    std::string mode = (argc > 1) ? argv[1] : "acc";
    uint16_t port = 9001;
    if (mode == "ac") port = 9003;
    else if (mode == "acevo") port = 9005;
    else if (mode == "rrre") port = 9007;
    else if (mode == "lmu" || mode == "rf2") port = 9009;
    else if (mode == "pmr") port = 7576;
    else mode = "acc";

#ifdef _WIN32
    ::timeBeginPeriod(1);
    WSADATA wsa{};
    ::WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    sock_t sock = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(port);
    ::inet_pton(AF_INET, "127.0.0.1", &dest.sin_addr);

    std::cout << "Mock Telemetry [100Hz Precision] -> " << mode << " su 127.0.0.1:" << port << "\n";
    const auto t0 = std::chrono::steady_clock::now();
    auto next_tick = t0;
    uint64_t tick = 0;

    while (g_running.load()) {
        next_tick += std::chrono::milliseconds(10); // 100 Hz esatti
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

        // Giro fluido da 24s con progressione continua
        const double lap_cycle = std::fmod(elapsed, 24.0);
        int gear = 1;
        double prog = 0.0;
        if (lap_cycle < 18.0) {
            const double seg = lap_cycle / 3.0;
            gear = std::min(6, static_cast<int>(seg) + 1);
            prog = seg - std::floor(seg);
        } else {
            const double brk = (lap_cycle - 18.0) / 1.5;
            gear = std::max(2, 6 - static_cast<int>(brk));
            prog = 1.0 - (brk - std::floor(brk));
        }

        const int max_rpm = 8500;
        const int rpm = static_cast<int>(3500.0 + prog * 4950.0);
        const float speed = static_cast<float>((gear - 1) * 42.0 + prog * 48.0 + 40.0);
        const float fuel = std::max(1.5f, 42.0f - static_cast<float>(elapsed * 0.05));
        const float tyre_t = 82.0f + static_cast<float>(std::sin(elapsed * 0.3) * 4.0);

        if (mode == "acc") {
            osw::sat::AccShmPacket p{}; p.rpms = rpm; p.max_rpm = max_rpm; p.gear = gear + 1;
            p.speed_kmh = speed; p.fuel = fuel; p.tc_level = 3; p.abs_level = 2; p.brake_bias = 56.4f;
            for (int i = 0; i < 4; ++i) { p.tyre_temp[i] = tyre_t; p.tyre_press[i] = 26.8f; }
            ::sendto(sock, reinterpret_cast<const char*>(&p), sizeof(p), 0, reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));
        } else if (mode == "ac" || mode == "acevo") {
            osw::sat::AcSmPacket p{}; p.rpm = rpm; p.max_rpm = max_rpm; p.speed_f = speed; p.gear_raw = gear + 1;
            p.fuel_l = fuel; p.max_fuel_l = 65.0f; p.t_fl = p.t_fr = p.t_rl = p.t_rr = tyre_t;
            for (int i = 0; i < 4; ++i) p.press[i] = 26.5f;
            ::sendto(sock, reinterpret_cast<const char*>(&p), sizeof(p), 0, reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));
        } else if (mode == "rrre") {
            osw::sat::R3eSmPacket p{}; p.rpm = rpm; p.max_rpm = max_rpm; p.speed_f = speed; p.gear_raw = gear;
            p.fuel_l = fuel; p.max_fuel_l = 70.0f; p.t_fl = p.t_fr = p.t_rl = p.t_rr = tyre_t;
            for (int i = 0; i < 4; ++i) p.press[i] = 27.1f;
            ::sendto(sock, reinterpret_cast<const char*>(&p), sizeof(p), 0, reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));
        } else if (mode == "lmu") {
            osw::sat::LmuShmPacket p{}; p.gear = gear; p.rpm = rpm; p.max_rpm = max_rpm; p.speed_kmh = speed; p.fuel = fuel;
            for (int i = 0; i < 4; ++i) { p.wheels[i].press_psi = 25.4f; p.wheels[i].temp_mid = tyre_t; }
            ::sendto(sock, reinterpret_cast<const char*>(&p), sizeof(p), 0, reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));
        } else if (mode == "pmr") {
            if (tick % 5 == 0) { // Progresso giro a 20 Hz come nel gioco reale
                std::vector<uint8_t> prog_p(64, 0); prog_p[0] = 1;
                write_unaligned<float>(prog_p.data(), prog_p.size() - 41, static_cast<float>(lap_cycle / 24.0));
                ::sendto(sock, reinterpret_cast<const char*>(prog_p.data()), static_cast<int>(prog_p.size()), 0, reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));
            }
            std::vector<uint8_t> tel(964, 0); tel[0] = 2; tel[3] = 1;
            write_unaligned<float>(tel.data(), 76, tyre_t); write_unaligned<float>(tel.data(), 200, tyre_t);
            write_unaligned<float>(tel.data(), 324, tyre_t); write_unaligned<float>(tel.data(), 448, tyre_t);
            write_unaligned<float>(tel.data(), 140, speed / 3.6f); write_unaligned<float>(tel.data(), 508, fuel);
            write_unaligned<float>(tel.data(), 616, static_cast<float>(rpm)); tel[821] = static_cast<uint8_t>(gear);
            write_unaligned<float>(tel.data(), 924, static_cast<float>(max_rpm));
            ::sendto(sock, reinterpret_cast<const char*>(tel.data()), static_cast<int>(tel.size()), 0, reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));
        }

        if (++tick % 100 == 0) std::printf("\r[100Hz | %s] G:%d | %3.0f km/h | %4d RPM   ", mode.c_str(), gear, speed, rpm);
        std::this_thread::sleep_until(next_tick);
    }
    CLOSE_SOCK(sock);
#ifdef _WIN32
    ::WSACleanup();
    ::timeEndPeriod(1);
#endif
    return 0;
}
