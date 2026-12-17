#pragma once
#include "core/telemetry_source.hpp"
#include <cstdint>
#include <vector>

namespace telemetry::adapters {

class MultiPortUdpSource : public core::ITelemetrySource {
public:
    // Di default ascolta le porte standard Proton SHM: 9001 (ACC), 9003 (AC), 9005 (LMU/rF2), 9007 (ACE), 9009 (RRRE)
    explicit MultiPortUdpSource(std::vector<uint16_t> ports = {9001, 9003, 9005, 9007, 9009});
    ~MultiPortUdpSource() override;

    MultiPortUdpSource(const MultiPortUdpSource&) = delete;
    MultiPortUdpSource& operator=(const MultiPortUdpSource&) = delete;

    [[nodiscard]] std::string_view name() const noexcept override;
    [[nodiscard]] bool connect() override;
    void disconnect() noexcept override;
    [[nodiscard]] std::optional<TelemetryFrame> poll() override;

    [[nodiscard]] uint16_t active_port() const noexcept { return active_port_; }

private:
    std::vector<uint16_t> ports_;
    std::vector<int> sockets_;
    uint16_t active_port_{0};
};

} // namespace telemetry::adapters
