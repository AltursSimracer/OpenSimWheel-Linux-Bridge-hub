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

#include "adapters/multi_port_udp_source.hpp"
#include "adapters/udp_parser.hpp"
#include "adapters/proton_shm_parser.hpp"
#include <array>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using sock_len_t = int;
#else
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using sock_len_t = socklen_t;
#endif

namespace telemetry::adapters {

namespace {
void close_raw_socket(std::intptr_t fd) noexcept {
    if (fd < 0) return;
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(fd));
#else
    close(static_cast<int>(fd));
#endif
}
} // namespace

MultiPortUdpSource::MultiPortUdpSource(std::vector<uint16_t> ports)
    : ports_(std::move(ports)) {}

MultiPortUdpSource::~MultiPortUdpSource() {
    disconnect();
}

bool MultiPortUdpSource::connect() {
    disconnect();
    for (uint16_t port : ports_) {
        if (port == 0) continue;
#ifdef _WIN32
        SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == INVALID_SOCKET) continue;
        u_long mode = 1;
        ioctlsocket(s, FIONBIO, &mode);
        auto fd = static_cast<std::intptr_t>(s);
#else
        int s = socket(AF_INET, SOCK_DGRAM, 0);
        if (s < 0) continue;
        int flags = fcntl(s, F_GETFL, 0);
        fcntl(s, F_SETFL, flags | O_NONBLOCK);
        auto fd = static_cast<std::intptr_t>(s);
#endif
        int reuse = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        int rcvbuf = 16384;
        setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&rcvbuf), sizeof(rcvbuf));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(port);

        if (bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
            close_raw_socket(fd);
            continue;
        }
        if (port == 7576) {
            struct ip_mreq mreq{};
            mreq.imr_multiaddr.s_addr = htonl(0xE0000096u);
            mreq.imr_interface.s_addr = htonl(INADDR_ANY);
            setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<const char*>(&mreq), sizeof(mreq));
        }
        sockets_.push_back(BoundSocket{port, fd});
    }
    return !sockets_.empty();
}

void MultiPortUdpSource::disconnect() noexcept {
    for (auto& bs : sockets_) {
        close_raw_socket(bs.fd);
        bs.fd = -1;
    }
    sockets_.clear();
    active_port_ = 0;
}

std::optional<TelemetryFrame> MultiPortUdpSource::poll() {
    std::array<uint8_t, 2048> buffer{};
    // Controlla per prima la porta già attiva (es. 7576 PMR) per azzerare la latenza di scansione
    std::vector<BoundSocket> ordered_sockets;
    ordered_sockets.reserve(sockets_.size());
    for (const auto& bs : sockets_) {
        if (bs.port == active_port_ && active_port_ != 0) ordered_sockets.push_back(bs);
    }
    for (const auto& bs : sockets_) {
        if (bs.port != active_port_ || active_port_ == 0) ordered_sockets.push_back(bs);
    }
    for (const auto& bs : ordered_sockets) {
        if (bs.fd < 0) continue;
        std::optional<TelemetryFrame> latest_frame;
        int drained = 0;
        while (drained < 1024) {
            sockaddr_in sender{};
            sock_len_t sender_len = sizeof(sender);
#ifdef _WIN32
            const int n = recvfrom(static_cast<SOCKET>(bs.fd), reinterpret_cast<char*>(buffer.data()),
                                   static_cast<int>(buffer.size()), 0,
                                   reinterpret_cast<sockaddr*>(&sender), &sender_len);
#else
            const ssize_t n = recvfrom(static_cast<int>(bs.fd), buffer.data(), buffer.size(), 0,
                                       reinterpret_cast<sockaddr*>(&sender), &sender_len);
#endif
            if (n <= 0) break;
            ++drained;
            const auto sz = static_cast<std::size_t>(n);
            const auto bytes_view = std::as_bytes(std::span(buffer.data(), sz));
            if (auto pc_frame = parse_udp_packet(bytes_view)) {
                active_port_ = bs.port;
                if (bs.port == 7576) {
                    active_source_ = "Project Motor Racing (UDP 7576)";
                } else {
                    active_source_ = "PC Sim (UDP " + std::to_string(bs.port) + ")";
                }
                latest_frame = pc_frame;
                continue;
            }
            if (auto shm_frame = ProtonShmParser::parse(bytes_view)) {
                active_port_ = bs.port;
                active_source_ = "Proton SHM (UDP " + std::to_string(bs.port) + ")";
                latest_frame = shm_frame;
                continue;
            }
            ConsoleProtocolHint hint = ConsoleProtocolHint::Auto;
            if (bs.port == 33739) hint = ConsoleProtocolHint::Gt7PlayStation;
            else if (bs.port == 5300) hint = ConsoleProtocolHint::ForzaXbox;
            else if (bs.port == 20778) hint = ConsoleProtocolHint::F1Console;

            if (bs.port != 7576) {
                if (auto con_frame = console_parser_.parse(buffer.data(), sz, hint)) {
                    active_port_ = bs.port;
                    active_source_ = console_parser_.detected_simulator();
                    latest_frame = con_frame;
                    continue;
                }
            }
            ExtraSimHint xhint = ExtraSimHint::Auto;
            if (bs.port == 20777) xhint = ExtraSimHint::CodemastersRally;
            else if (bs.port == 4444) xhint = ExtraSimHint::OutGauge;
            else if (bs.port == 5606) xhint = ExtraSimHint::SmsUdp;
            else if (bs.port == 9011) xhint = ExtraSimHint::ScsTruck;

            // Su porta 7576 (PMR) non usare i parser console/rally per evitare falsi positivi da 264 byte
            if (bs.port != 7576 && active_port_ != 7576) {
                if (auto ex_frame = extra_parser_.parse(buffer.data(), sz, xhint)) {
                    active_port_ = bs.port;
                    active_source_ = extra_parser_.detected_simulator();
                    latest_frame = ex_frame;
                    continue;
                }
            }
        }
        if (latest_frame.has_value()) {
            return latest_frame;
        }
    }
    return std::nullopt;
}

} // namespace telemetry::adapters
