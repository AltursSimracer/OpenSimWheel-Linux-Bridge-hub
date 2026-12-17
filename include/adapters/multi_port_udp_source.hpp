#pragma once
#include "adapters/console_parser.hpp"
#include "adapters/extra_sim_parser.hpp"
#include "core/telemetry_source.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace telemetry::adapters {

class MultiPortUdpSource final : public core::ITelemetrySource {
public:
    explicit MultiPortUdpSource(std::vector<uint16_t> ports);
    ~MultiPortUdpSource() override;

    MultiPortUdpSource(const MultiPortUdpSource&) = delete;
    MultiPortUdpSource& operator=(const MultiPortUdpSource&) = delete;

    [[nodiscard]] std::string_view name() const noexcept override { return "MultiPortUDP+Console"; }
    [[nodiscard]] bool connect() override;
    void disconnect() noexcept override;
    [[nodiscard]] std::optional<TelemetryFrame> poll() override;

    [[nodiscard]] uint16_t active_port() const noexcept { return active_port_; }
    [[nodiscard]] const std::string& active_source_name() const noexcept { return active_source_; }

private:
    struct BoundSocket {
        uint16_t port{0};
        std::intptr_t fd{-1};
    };

    std::vector<uint16_t> ports_;
    std::vector<BoundSocket> sockets_;
    uint16_t active_port_{0};
    std::string active_source_{"Standby"};
    ConsoleTelemetryParser console_parser_{};
    ExtraSimParser extra_parser_{};
};

} // namespace telemetry::adapters
