#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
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

#ifdef _WIN32
using SocketHandle = SOCKET;
constexpr SocketHandle INVALID_SOCK = INVALID_SOCKET;
#else
using SocketHandle = int;
constexpr SocketHandle INVALID_SOCK = -1;
#endif

class UdpSocket {
public:
    UdpSocket();
    ~UdpSocket();

    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    UdpSocket(UdpSocket&& other) noexcept;
    UdpSocket& operator=(UdpSocket&& other) noexcept;

    [[nodiscard]] bool is_valid() const noexcept { return fd_ != INVALID_SOCK; }
    [[nodiscard]] bool bind(std::string_view ip, uint16_t port);
    void set_non_blocking(bool non_blocking) noexcept;

    bool send_to(std::span<const std::byte> data, std::string_view ip, uint16_t port) const;
    bool send_to(std::span<const uint8_t> data, std::string_view ip, uint16_t port) const {
        return send_to(std::as_bytes(data), ip, port);
    }
    bool send_to(const void* data, size_t size, const std::string& ip, uint16_t port) const {
        if (!data || size == 0) return false;
        return send_to(std::span<const std::byte>{static_cast<const std::byte*>(data), size}, ip, port);
    }
    bool send_to(const std::vector<uint8_t>& buffer, const std::string& ip, uint16_t port) const {
        return send_to(std::as_bytes(std::span{buffer}), ip, port);
    }

    int recv_from(std::span<std::byte> buffer, std::string* sender_ip = nullptr, uint16_t* sender_port = nullptr) const;
    int recv_from(std::span<uint8_t> buffer, std::string* sender_ip = nullptr, uint16_t* sender_port = nullptr) const {
        return recv_from(std::as_writable_bytes(buffer), sender_ip, sender_port);
    }
    int recv_from(void* buffer, size_t max_size, std::string* sender_ip = nullptr, uint16_t* sender_port = nullptr) const {
        if (!buffer || max_size == 0) return -1;
        return recv_from(std::span<std::byte>{static_cast<std::byte*>(buffer), max_size}, sender_ip, sender_port);
    }

    void close() noexcept;

private:
    SocketHandle fd_{INVALID_SOCK};
};

} // namespace osw
