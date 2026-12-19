/*
 * OpenSimWheel HUB 2 - Telemetry & Direct Drive Control Suite
 * Copyright (C) 2026 AltursSimracer
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://gnu.org>.
 */

#include "device/network/f1_udp_output.hpp"
#include "device/network/f1_udp_protocol.hpp"
#include <algorithm>
#include <utility>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #pragma comment(lib, "ws2_32.lib")
#else
  #include <arpa/inet.h>
  #include <netinet/in.h>
  #include <sys/socket.h>
  #include <unistd.h>
#endif

namespace telemetry::device::network {

F1UdpOutput::F1UdpOutput(std::string target_ip, uint16_t target_port, uint16_t max_hz)
    : target_ip_(std::move(target_ip)),
      target_port_(target_port),
      min_interval_(1000 / std::clamp<uint16_t>(max_hz, 1, 100)) {}

F1UdpOutput::~F1UdpOutput() {
    close();
}

std::string_view F1UdpOutput::device_name() const noexcept {
    return "F1_2020_UDP_Output";
}

void F1UdpOutput::set_target(std::string target_ip, uint16_t target_port) {
    target_ip_ = std::move(target_ip);
    target_port_ = target_port;
}

bool F1UdpOutput::open() {
    if (socket_fd_ != -1) {
        return true;
    }

#ifdef _WIN32
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        return false;
    }
#endif

    const int fd = static_cast<int>(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    if (fd < 0) {
        return false;
    }

    int broadcast = 1;
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&broadcast), sizeof(broadcast));

    socket_fd_ = fd;
    return true;
}

void F1UdpOutput::close() noexcept {
    if (socket_fd_ != -1) {
#ifdef _WIN32
        closesocket(socket_fd_);
        WSACleanup();
#else
        ::close(socket_fd_);
#endif
        socket_fd_ = -1;
    }
}

bool F1UdpOutput::send(const TelemetryFrame& frame) {
    if (target_ip_.empty() || target_port_ == 0) {
        return false;
    }

    const auto now = std::chrono::steady_clock::now();
    if (last_send_time_.time_since_epoch().count() != 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - last_send_time_) < min_interval_) {
        return true; // Throttling attivo (es. 40Hz): non satura il Wi-Fi
    }
    last_send_time_ = now;

    if (socket_fd_ == -1 && !open()) {
        return false;
    }

    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(target_port_);
    if (inet_pton(AF_INET, target_ip_.c_str(), &dest.sin_addr) != 1) {
        return false;
    }

    const float session_sec = std::chrono::duration<float>(now - start_time_).count();
    ++frame_id_;

    const auto pkt6 = F1UdpProtocol::encode_car_telemetry(frame, frame_id_, session_sec);
    const auto sent6 = sendto(socket_fd_, reinterpret_cast<const char*>(&pkt6), sizeof(pkt6), 0,
                              reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));

    // Invia Packet 7 (CarStatus) 1 volta ogni 4 frame (~10Hz) per risparmiare banda Wi-Fi
    if ((frame_id_ % 4U) == 0U) {
        const auto pkt7 = F1UdpProtocol::encode_car_status(frame, frame_id_, session_sec);
        sendto(socket_fd_, reinterpret_cast<const char*>(&pkt7), sizeof(pkt7), 0,
               reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));
    }

    return sent6 > 0 && static_cast<std::size_t>(sent6) == sizeof(pkt6);
}

} // namespace telemetry::device::network
