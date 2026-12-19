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
#include "core/telemetry_frame.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace telemetry::adapters {

enum class ConsoleProtocolHint : uint8_t {
    Auto = 0,
    Gt7PlayStation = 1,
    ForzaXbox = 2,
    F1Console = 3
};

class ConsoleTelemetryParser {
public:
    ConsoleTelemetryParser() noexcept = default;

    [[nodiscard]] std::optional<TelemetryFrame> parse(
        const uint8_t* data,
        std::size_t size,
        ConsoleProtocolHint hint = ConsoleProtocolHint::Auto);

    [[nodiscard]] const std::string& detected_simulator() const noexcept { return detected_sim_; }

    static void salsa20_gt7_crypt(const uint8_t* in, uint8_t* out, std::size_t len) noexcept;

private:
    std::string detected_sim_{"Console"};

    float f1_rpm_{0.0f};
    float f1_max_rpm_{13000.0f};
    float f1_speed_kmh_{0.0f};
    int8_t f1_gear_{0};
    float f1_throttle_{0.0f};
    float f1_brake_{0.0f};
    float f1_clutch_{0.0f};
    bool f1_drs_{false};
    uint8_t f1_tc_{0};
    uint8_t f1_abs_{0};
    float f1_brake_bias_{56.0f};
    float f1_fuel_{0.0f};
    float f1_fuel_cap_{110.0f};
    float f1_ers_pct_{0.0f};
    bool f1_ers_active_{false};
    uint8_t f1_flag_{0};
    float f1_tyre_temp_[4]{85.0f, 85.0f, 85.0f, 85.0f};
    float f1_tyre_wear_[4]{0.0f, 0.0f, 0.0f, 0.0f};
};

} // namespace telemetry::adapters
