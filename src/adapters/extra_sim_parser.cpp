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

#include "adapters/extra_sim_parser.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace telemetry::adapters {

namespace {

inline uint32_t rd_u32_le(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

inline uint16_t rd_u16_le(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline float rd_f32_le(const uint8_t* p) noexcept {
    const uint32_t u = rd_u32_le(p);
    float f = 0.0f;
    std::memcpy(&f, &u, sizeof(float));
    return std::isfinite(f) ? f : 0.0f;
}

} // namespace

std::optional<TelemetryFrame> ExtraSimParser::parse(
    const uint8_t* data,
    std::size_t size,
    ExtraSimHint hint) {
    if (data == nullptr || size < 64) {
        return std::nullopt;
    }

    // 1. Dirt Rally 2.0 / EA Sports WRC (Codemasters Extra Data Mode 3 = 264 byte)
    if (hint == ExtraSimHint::CodemastersRally) {
        if (size >= 264) {
            const float speed_ms = rd_f32_le(data + 28);   // float[7] m/s
            const float throttle = rd_f32_le(data + 116);  // float[29] 0..1
            const float brake    = rd_f32_le(data + 124);  // float[31] 0..1
            const float clutch   = rd_f32_le(data + 128);  // float[32] 0..1
            const float gear_f   = rd_f32_le(data + 132);  // float[33] -1=R, 0=N, 1..8
            const float rpm_raw  = rd_f32_le(data + 148);  // float[37] rad/s -> * 9.5493 = RPM
            const float max_raw  = rd_f32_le(data + 252);  // float[63] max rad/s -> * 9.5493

            const float rpm = (rpm_raw > 1200.0f) ? rpm_raw : (rpm_raw * 9.5492966f);
            const float max_rpm = (max_raw > 1200.0f) ? max_raw : ((max_raw > 100.0f) ? (max_raw * 9.5492966f) : 8500.0f);

            if (speed_ms >= -5.0f && speed_ms <= 150.0f && rpm > 100.0f && rpm <= 22000.0f && max_raw > 10.0f) {
                TelemetryFrame f{};
                f.speed_kmh = std::max(0.0f, speed_ms * 3.6f);
                f.rpm = rpm;
                f.max_rpm = std::max(2000.0f, max_rpm);
                f.gear = static_cast<int8_t>(std::clamp(static_cast<int>(std::lround(gear_f)), -1, 8));
                f.throttle = std::clamp(throttle, 0.0f, 1.0f);
                f.brake = std::clamp(brake, 0.0f, 1.0f);
                f.clutch = std::clamp(clutch, 0.0f, 1.0f);
                f.tyre_temp_c[0] = rd_f32_le(data + 204);
                f.tyre_temp_c[1] = rd_f32_le(data + 208);
                f.tyre_temp_c[2] = rd_f32_le(data + 212);
                f.tyre_temp_c[3] = rd_f32_le(data + 216);
                detected_sim_ = "Dirt Rally 2.0 / EA WRC";
                return f;
            }
        }
    }

    // 2. BeamNG.drive / Live for Speed (OutGauge UDP: 92 o 96 byte)
    if (hint == ExtraSimHint::OutGauge || size == 92 || size == 96) {
        if (size >= 92) {
            const uint8_t gear_raw = data[10]; // 0=R, 1=N, 2=1st, 3=2nd...
            const float speed_ms   = rd_f32_le(data + 12);
            const float rpm        = rd_f32_le(data + 16);
            const float fuel_pct   = rd_f32_le(data + 28);
            const float throttle   = rd_f32_le(data + 48);
            const float brake      = rd_f32_le(data + 52);
            const float clutch     = rd_f32_le(data + 56);

            if (gear_raw <= 12 && speed_ms >= -5.0f && speed_ms <= 160.0f && rpm >= 0.0f && rpm <= 22000.0f) {
                TelemetryFrame f{};
                f.gear = (gear_raw == 0) ? -1 : ((gear_raw == 1) ? 0 : static_cast<int8_t>(gear_raw - 1));
                f.speed_kmh = std::max(0.0f, speed_ms * 3.6f);
                f.rpm = rpm;
                f.max_rpm = (rpm > 8500.0f) ? (rpm + 500.0f) : 8500.0f;
                f.fuel_liters = std::clamp(fuel_pct, 0.0f, 1.0f) * 60.0f;
                f.throttle = std::clamp(throttle, 0.0f, 1.0f);
                f.brake = std::clamp(brake, 0.0f, 1.0f);
                f.clutch = std::clamp(clutch, 0.0f, 1.0f);
                detected_sim_ = "BeamNG.drive / LFS (OutGauge)";
                return f;
            }
        }
    }

    // 3. Automobilista 2 / Project CARS 2 (SMS UDP Packet Type 0: TelemetryData >= 530 byte)
    if (hint == ExtraSimHint::SmsUdp || (size >= 530 && size <= 560)) {
        const uint8_t pkt_type = data[10] & 0x0Fu;
        if (pkt_type == 0 && size >= 50) {
            const float speed_ms = rd_f32_le(data + 36);
            const uint16_t rpm = rd_u16_le(data + 40);
            const uint16_t max_rpm = rd_u16_le(data + 42);
            const uint8_t gear_nibble = data[45] & 0x0Fu; // 0=N, 1..8=marce, 15=R
            if (max_rpm >= 1500 && max_rpm <= 25000 && rpm <= 25000) {
                TelemetryFrame f{};
                f.throttle = data[30] / 255.0f;
                f.brake = data[29] / 255.0f;
                f.clutch = data[31] / 255.0f;
                f.speed_kmh = std::max(0.0f, speed_ms * 3.6f);
                f.rpm = static_cast<float>(rpm);
                f.max_rpm = static_cast<float>(max_rpm);
                f.gear = (gear_nibble == 15) ? -1 : ((gear_nibble == 0) ? 0 : static_cast<int8_t>(gear_nibble));
                f.fuel_liters = std::max(0.0f, rd_f32_le(data + 32)) * 80.0f;
                detected_sim_ = "Automobilista 2 / pCARS2";
                return f;
            }
        }
    }

    // 4. Euro Truck Simulator 2 / American Truck Simulator (SCS Telemetry Bridge >= 80 byte, magic "SCST")
    if (hint == ExtraSimHint::ScsTruck || (size >= 80 && std::memcmp(data, "SCST", 4) == 0)) {
        if (size >= 80 && std::memcmp(data, "SCST", 4) == 0) {
            TelemetryFrame f{};
            f.speed_kmh = std::max(0.0f, rd_f32_le(data + 8) * 3.6f);
            f.rpm = std::max(0.0f, rd_f32_le(data + 12));
            const float mr = rd_f32_le(data + 16);
            f.max_rpm = (mr > 800.0f) ? mr : 2500.0f;
            const int32_t g = static_cast<int32_t>(rd_u32_le(data + 20));
            f.gear = static_cast<int8_t>(std::clamp(g, -4, 18));
            f.throttle = std::clamp(rd_f32_le(data + 24), 0.0f, 1.0f);
            f.brake = std::clamp(rd_f32_le(data + 28), 0.0f, 1.0f);
            f.clutch = std::clamp(rd_f32_le(data + 32), 0.0f, 1.0f);
            f.fuel_liters = std::max(0.0f, rd_f32_le(data + 36));
            detected_sim_ = "ETS2 / ATS (SCS Truck)";
            return f;
        }
    }

    return std::nullopt;
}

} // namespace telemetry::adapters
