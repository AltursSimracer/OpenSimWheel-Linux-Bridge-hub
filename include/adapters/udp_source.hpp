#pragma once
#include "core/telemetry_source.hpp"
#include <cstdint>
#include <string>

namespace telemetry::adapters {

class UdpSource : public core::ITelemetrySource {
public:
    explicit UdpSource(uint16_t port);
    ~UdpSource() override;

    UdpSource(const UdpSource&) = delete;
    UdpSource& operator=(const UdpSource&) = delete;

    [[nodiscard]] std::string_view name() const noexcept override;
    [[nodiscard]] bool connect() override;
    void disconnect() noexcept override;
    [[nodiscard]] std::optional<TelemetryFrame> poll() override;

private:
    uint16_t port_;
    int socket_fd_{-1};
    std::string source_name_;
};

} // namespace telemetry::adapters
