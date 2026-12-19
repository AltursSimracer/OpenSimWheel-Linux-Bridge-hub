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
#include "device/device_output.hpp"
#include <cstdint>

namespace telemetry::core {

class BridgeEngine {
public:
    BridgeEngine(ITelemetrySource& source, device::IDeviceOutput& output) noexcept;

    bool tick();
    [[nodiscard]] static uint16_t compute_rpm_leds(float rpm, float max_rpm) noexcept;

private:
    ITelemetrySource& source_;
    device::IDeviceOutput& output_;
};

} // namespace telemetry::core
