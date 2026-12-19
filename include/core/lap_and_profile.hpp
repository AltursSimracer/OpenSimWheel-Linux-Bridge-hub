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
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace telemetry::core {

struct LapRecord {
    int lap_number{0};
    double lap_time_sec{0.0};
    double delta_to_best_sec{0.0};
    double max_speed_kmh{0.0};
    bool is_best{false};
};

class LapTelemetryTracker {
public:
    void update(const TelemetryFrame& frame, double monotonic_sec);
    void reset();

    [[nodiscard]] double current_lap_time_sec() const noexcept { return current_lap_sec_; }
    [[nodiscard]] double best_lap_time_sec() const noexcept { return best_lap_sec_; }
    [[nodiscard]] double last_lap_time_sec() const noexcept { return last_lap_sec_; }
    [[nodiscard]] double live_delta_sec() const noexcept { return live_delta_sec_; }
    [[nodiscard]] const std::vector<LapRecord>& history() const noexcept { return laps_; }
    [[nodiscard]] bool export_csv(const std::string& filepath) const;

private:
    struct DistPoint {
        float dist_m{0.0f};
        double elapsed_sec{0.0};
    };

    double lap_start_sec_{-1.0};
    double current_lap_sec_{0.0};
    double best_lap_sec_{0.0};
    double last_lap_sec_{0.0};
    double live_delta_sec_{0.0};
    float prev_dist_m_{-1.0f};
    float current_lap_max_speed_{0.0f};

    std::vector<DistPoint> current_trace_;
    std::vector<DistPoint> best_trace_;
    std::vector<LapRecord> laps_;
};

struct AutoSimProfile {
    std::string profile_name{"GT3 / Endurance"};
    uint16_t steering_angle_deg{540};
    uint8_t shift_led_pct{94};
};

class AutoProfileManager {
public:
    [[nodiscard]] static AutoSimProfile resolve_for_source(std::string_view sim_name, float max_rpm) noexcept;
    static bool apply_pxn_hardware_angle(uint16_t degrees, uint8_t force_pct = 100);
};

} // namespace telemetry::core
