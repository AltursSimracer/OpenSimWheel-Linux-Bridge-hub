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
