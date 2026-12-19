#include "osw/udp_socket.hpp"
#include <cstring>
#include <utility>

#ifdef _WIN32
#include <mutex>
namespace {
void ensure_winsock() {
    static std::once_flag flag;
    std::call_once(flag, []() {
        WSADATA wsa{};
        ::WSAStartup(MAKEWORD(2, 2), &wsa);
    });
}
} // namespace
#endif

namespace osw {

UdpSocket::UdpSocket() {
#ifdef _WIN32
    ensure_winsock();
    fd_ = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#else
    fd_ = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_UDP);
#endif
    if (fd_ != INVALID_SOCK) {
        int reuse = 1;
        ::setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));
        int broadcast = 1;
        ::setsockopt(fd_, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&broadcast), sizeof(broadcast));
    }
}

UdpSocket::~UdpSocket() {
    close();
}

UdpSocket::UdpSocket(UdpSocket&& other) noexcept
    : fd_(std::exchange(other.fd_, INVALID_SOCK)) {}

UdpSocket& UdpSocket::operator=(UdpSocket&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = std::exchange(other.fd_, INVALID_SOCK);
    }
    return *this;
}

void UdpSocket::close() noexcept {
    if (fd_ != INVALID_SOCK) {
#ifdef _WIN32
        ::closesocket(fd_);
#else
        ::close(fd_);
#endif
        fd_ = INVALID_SOCK;
    }
}

bool UdpSocket::bind(std::string_view ip, uint16_t port) {
    if (fd_ == INVALID_SOCK) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (ip.empty() || ip == "0.0.0.0") {
        addr.sin_addr.s_addr = INADDR_ANY;
    } else {
        std::string ip_z{ip};
        if (::inet_pton(AF_INET, ip_z.c_str(), &addr.sin_addr) <= 0) return false;
    }
    if (::bind(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) return false;

    ip_mreq mreq{};
    if (::inet_pton(AF_INET, "224.0.0.1", &mreq.imr_multiaddr) == 1) {
        mreq.imr_interface.s_addr = INADDR_ANY;
        ::setsockopt(fd_, IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<const char*>(&mreq), sizeof(mreq));
    }
    return true;
}

void UdpSocket::set_non_blocking(bool non_blocking) noexcept {
    if (fd_ == INVALID_SOCK) return;
#ifdef _WIN32
    u_long mode = non_blocking ? 1 : 0;
    ::ioctlsocket(fd_, FIONBIO, &mode);
#else
    int flags = ::fcntl(fd_, F_GETFL, 0);
    if (flags < 0) return;
    if (non_blocking) flags |= O_NONBLOCK;
    else flags &= ~O_NONBLOCK;
    ::fcntl(fd_, F_SETFL, flags);
#endif
}

bool UdpSocket::send_to(std::span<const std::byte> data, std::string_view ip, uint16_t port) const {
    if (fd_ == INVALID_SOCK || data.empty()) return false;
    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(port);
    std::string ip_z{ip};
    if (::inet_pton(AF_INET, ip_z.c_str(), &dest.sin_addr) <= 0) return false;

    const auto sent = ::sendto(
        fd_,
        reinterpret_cast<const char*>(data.data()),
        data.size(),
        0,
        reinterpret_cast<const sockaddr*>(&dest),
        sizeof(dest)
    );
    return sent == static_cast<ssize_t>(data.size());
}

int UdpSocket::recv_from(std::span<std::byte> buffer, std::string* sender_ip, uint16_t* sender_port) const {
    if (fd_ == INVALID_SOCK || buffer.empty()) return -1;
    sockaddr_in src{};
    socklen_t src_len = sizeof(src);
    const auto n = ::recvfrom(
        fd_,
        reinterpret_cast<char*>(buffer.data()),
        buffer.size(),
        0,
        reinterpret_cast<sockaddr*>(&src),
        &src_len
    );
    if (n > 0) {
        if (sender_ip) {
            char ip_str[INET_ADDRSTRLEN]{};
            ::inet_ntop(AF_INET, &src.sin_addr, ip_str, sizeof(ip_str));
            *sender_ip = ip_str;
        }
        if (sender_port) {
            *sender_port = ntohs(src.sin_port);
        }
    }
    return static_cast<int>(n);
}

} // namespace osw
