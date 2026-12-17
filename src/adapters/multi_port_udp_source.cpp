#include "adapters/multi_port_udp_source.hpp"
#include "adapters/proton_shm_parser.hpp"
#include "adapters/udp_parser.hpp"
#include <array>
#include <utility>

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

MultiPortUdpSource::MultiPortUdpSource(std::vector<uint16_t> ports)
    : ports_(std::move(ports)) {}

MultiPortUdpSource::~MultiPortUdpSource() {
    disconnect();
}

std::string_view MultiPortUdpSource::name() const noexcept {
    return "Proton_MultiPort_UDP_Sniffer";
}

bool MultiPortUdpSource::connect() {
    if (!sockets_.empty()) {
        return true;
    }

#ifdef _WIN32
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        return false;
    }
#endif

    for (const uint16_t port : ports_) {
        const int fd = static_cast<int>(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
        if (fd < 0) continue;

        int reuse = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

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
        addr.sin_port = htons(port);

        if (bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) == 0) {
            sockets_.push_back(fd);
        } else {
#ifdef _WIN32
            closesocket(fd);
#else
            ::close(fd);
#endif
        }
    }

    return !sockets_.empty();
}

void MultiPortUdpSource::disconnect() noexcept {
    for (const int fd : sockets_) {
        if (fd >= 0) {
#ifdef _WIN32
            closesocket(fd);
#else
            ::close(fd);
#endif
        }
    }
    sockets_.clear();
    active_port_ = 0;
#ifdef _WIN32
    WSACleanup();
#endif
}

std::optional<TelemetryFrame> MultiPortUdpSource::poll() {
    std::array<std::byte, 2048> buffer{};
    std::optional<TelemetryFrame> latest_frame;

    for (std::size_t i = 0; i < sockets_.size(); ++i) {
        const int fd = sockets_[i];
        // Svuota eventuali pacchetti accumulati per prendere sempre il più recente (zero lag)
        while (true) {
            const auto received = recv(
                fd,
                reinterpret_cast<char*>(buffer.data()),
                static_cast<int>(buffer.size()),
                0
            );
            if (received <= 0) {
                break;
            }

            const std::span<const std::byte> view(buffer.data(), static_cast<std::size_t>(received));
            auto parsed = ProtonShmParser::parse(view);
            if (!parsed.has_value()) {
                parsed = parse_udp_packet(view);
            }
            if (parsed.has_value()) {
                latest_frame = parsed;
                if (i < ports_.size()) {
                    active_port_ = ports_[i];
                }
            }
        }
    }

    return latest_frame;
}

} // namespace telemetry::adapters
