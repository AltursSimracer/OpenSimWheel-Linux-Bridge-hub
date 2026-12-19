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

#include "core/bridge_engine.hpp"
#include <algorithm>
#include <cmath>

namespace telemetry::core {

BridgeEngine::BridgeEngine(ITelemetrySource& source, device::IDeviceOutput& output) noexcept
    : source_(source), output_(output) {}

uint16_t BridgeEngine::compute_rpm_leds(float rpm, float max_rpm) noexcept {
    if (max_rpm <= 0.0f || rpm <= 0.0f) {
        return 0;
    }
    const float ratio = std::clamp(rpm / max_rpm, 0.0f, 1.0f);
    const auto active_leds = static_cast<uint8_t>(std::round(ratio * 16.0f));
    if (active_leds == 0) return 0;
    if (active_leds >= 16) return 0xFFFF;
    return static_cast<uint16_t>((1U << active_leds) - 1U);
}

bool BridgeEngine::tick() {
    const auto frame = source_.poll();
    if (!frame.has_value()) {
        return false;
    }
    return output_.send(*frame);
}

} // namespace telemetry::core
