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

#include "adapters/udp_source.hpp"
#include "adapters/udp_parser.hpp"
#include <array>
#include <cstring>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #pragma comment(lib, "ws2_32.lib")
#else
  #include <arpa/inet.h>
  #include <fcntl.h>
  #include <netinet/in.h>
  #include <sys/socket.h>
  #include <unistd.h>
#endif

namespace telemetry::adapters {

UdpSource::UdpSource(uint16_t port)
    : port_(port), source_name_("UDP_Port_" + std::to_string(port)) {}

UdpSource::~UdpSource() {
    disconnect();
}

std::string_view UdpSource::name() const noexcept {
    return source_name_;
}

bool UdpSource::connect() {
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

#ifdef _WIN32
    u_long mode = 1;
    ioctlsocket(fd, FIONBIO, &mode);
#else
    const int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port_);

    if (bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0) {
#ifdef _WIN32
        closesocket(fd);
#else
        close(fd);
#endif
        return false;
    }

    socket_fd_ = fd;
    return true;
}

void UdpSource::disconnect() noexcept {
    if (socket_fd_ != -1) {
#ifdef _WIN32
        closesocket(socket_fd_);
        WSACleanup();
#else
        close(socket_fd_);
#endif
        socket_fd_ = -1;
    }
}

std::optional<TelemetryFrame> UdpSource::poll() {
    if (socket_fd_ == -1) {
        return std::nullopt;
    }

    std::array<std::byte, 2048> buffer{};
    const auto received = recv(
        socket_fd_,
        reinterpret_cast<char*>(buffer.data()),
        static_cast<int>(buffer.size()),
        0
    );

    if (received <= 0) {
        return std::nullopt;
    }

    return parse_udp_packet(std::span<const std::byte>(buffer.data(), static_cast<size_t>(received)));
}

} // namespace telemetry::adapters
