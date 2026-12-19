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
