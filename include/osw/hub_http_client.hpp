#pragma once

#include <cstdint>
#include <string>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace osw {

// Interroga http://127.0.0.1:<port>/api/telemetry in modo rapido (timeout 15ms)
[[nodiscard]] inline std::string fetch_local_hub_telemetry(uint16_t port = 8080) {
#ifdef _WIN32
    (void)port;
    return {};
#else
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return {};

    timeval tv{};
    tv.tv_sec = 0;
    tv.tv_usec = 15000; // 15 ms max
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return {};
    }

    const char req[] = "GET /api/telemetry HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
    if (::send(fd, req, sizeof(req) - 1, 0) <= 0) {
        ::close(fd);
        return {};
    }

    std::string resp;
    char buf[2048];
    ssize_t n = 0;
    while ((n = ::recv(fd, buf, sizeof(buf), 0)) > 0) {
        resp.append(buf, static_cast<std::size_t>(n));
        if (resp.size() > 16384) break;
    }
    ::close(fd);

    const auto body_pos = resp.find("\r\n\r\n");
    if (body_pos == std::string::npos) return {};
    return resp.substr(body_pos + 4);
#endif
}

} // namespace osw
