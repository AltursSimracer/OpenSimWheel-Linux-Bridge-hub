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
#include "device/device_output.hpp"
#include <chrono>
#include <cstdint>
#include <string>

namespace telemetry::device::network {

class F1UdpOutput : public IDeviceOutput {
public:
    F1UdpOutput(std::string target_ip, uint16_t target_port = 20777, uint16_t max_hz = 40);
    ~F1UdpOutput() override;

    F1UdpOutput(const F1UdpOutput&) = delete;
    F1UdpOutput& operator=(const F1UdpOutput&) = delete;

    [[nodiscard]] std::string_view device_name() const noexcept override;
    [[nodiscard]] bool open() override;
    void close() noexcept override;
    [[nodiscard]] bool send(const TelemetryFrame& frame) override;

    void set_target(std::string target_ip, uint16_t target_port);

private:
    std::string target_ip_;
    uint16_t target_port_{20777};
    std::chrono::milliseconds min_interval_{25}; // 40Hz default anti-buffer-bloat Wi-Fi
    int socket_fd_{-1};
    uint32_t frame_id_{0};
    std::chrono::steady_clock::time_point start_time_{std::chrono::steady_clock::now()};
    std::chrono::steady_clock::time_point last_send_time_{};
};

} // namespace telemetry::device::network
