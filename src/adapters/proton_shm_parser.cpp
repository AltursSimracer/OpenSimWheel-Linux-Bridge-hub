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

#include "adapters/proton_shm_parser.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace telemetry::adapters {

namespace {

#pragma pack(push, 1)

// 1. Formato ACC ("ACCS"): <4siiiffffffffffffffiif17f (152 byte)
struct RawAccPacket {
    char magic[4];
    int32_t rpm;
    int32_t max_rpm;
    int32_t gear; // 0 = R, 1 = N, 2 = 1a...
    float speed_kmh;
    float fuel;
    float tyre_temp[4];
    float tyre_press[4];
    float tyre_wear[4];
    int32_t tc;
    int32_t abs;
    float brake_bias;
    float tyre_imo[12];
    float water_temp;
    float brake_temp[4];
};
static_assert(sizeof(RawAccPacket) == 152, "RawAccPacket deve essere 152 byte");

// 2. Formato AC / ACE ("ACSM"): <4siififfiiiiiiifffffffffffffffiifi14f (204 byte)
struct RawAcPacket {
    char magic[4];
    int32_t rpm;
    int32_t max_rpm;
    float speed_kmh;
    int32_t gear; // 0 = R, 1 = N, 2 = 1a...
    float fuel;
    float fuel_cap;
    int32_t cur_time_ms;
    int32_t last_time_ms;
    int32_t best_time_ms;
    int32_t s1_ms;
    int32_t s2_ms;
    int32_t lap;
    int32_t pos;
    float norm_spline;
    float tyre_temp[4];
    float air_temp;
    float road_temp;
    float tyre_press[4];
    float tyre_wear[4];
    int32_t tc;
    int32_t abs;
    float brake_bias;
    int32_t flag_id;
    float extra[14];
};
static_assert(sizeof(RawAcPacket) == 188, "RawAcPacket deve essere 188 byte");

// 3. Formato LMU / rF2: <idddddddddBBBbbBdddffBBB27f (232 byte)
struct RawLmuPacket {
    int32_t gear; // -1 = R, 0 = N, 1 = 1a...
    double rpm;
    double max_rpm;
    double speed_kmh;
    double water_temp;
    double fuel;
    double fuel_cap;
    double rear_bias;
    double bat_frac;
    double boost_tq;
    uint8_t boost_state;
    uint8_t tc;
    uint8_t abs;
    int8_t yellow_state;
    int8_t sector_flag;
    uint8_t place;
    double lap_dist;
    double best_lap;
    double last_lap;
    float soc_pct;
    float virt_en;
    uint8_t lap_num;
    uint8_t flap_act;
    uint8_t flap_leg;
    float wheels[20];
    float brake_temps[4];
    float throttle_pct;
    float brake_pct;
    float clutch_pct;
};
static_assert(sizeof(RawLmuPacket) == 225, "RawLmuPacket deve essere 225 byte");

#pragma pack(pop)

int8_t convert_ac_gear(int32_t ac_gear) noexcept {
    // In AC/ACC: 0 = R (-1), 1 = N (0), 2 = 1a (1)...
    return static_cast<int8_t>(std::clamp(ac_gear - 1, -1, 10));
}

FiaFlag convert_ac_flag(int32_t flag_id) noexcept {
    switch (flag_id) {
        case 1: return FiaFlag::Blue;
        case 2: return FiaFlag::Yellow;
        case 3: return FiaFlag::Black;
        case 4: return FiaFlag::White;
        case 6: return FiaFlag::Red;
        default: return FiaFlag::None;
    }
}

} // namespace

std::optional<TelemetryFrame> ProtonShmParser::parse(std::span<const std::byte> buffer) noexcept {
    if (buffer.size() == sizeof(RawAccPacket) &&
        std::memcmp(buffer.data(), "ACCS", 4) == 0) {
        RawAccPacket raw{};
        std::memcpy(&raw, buffer.data(), sizeof(RawAccPacket));

        TelemetryFrame frame{};
        frame.rpm = static_cast<float>(std::max(0, raw.rpm));
        frame.max_rpm = static_cast<float>(std::clamp(raw.max_rpm, 1000, 25000));
        frame.gear = convert_ac_gear(raw.gear);
        frame.speed_kmh = std::max(0.0f, raw.speed_kmh);
        frame.fuel_liters = std::max(0.0f, raw.fuel);
        frame.tc = static_cast<uint8_t>(std::clamp(raw.tc, 0, 15));
        frame.abs = static_cast<uint8_t>(std::clamp(raw.abs, 0, 15));
        frame.brake_bias = (raw.brake_bias > 1.0f) ? raw.brake_bias : (raw.brake_bias * 100.0f);

        for (std::size_t i = 0; i < 4; ++i) {
            frame.tyre_temp_c[i] = raw.tyre_temp[i];
            frame.tyre_press_psi[i] = raw.tyre_press[i];
            frame.tyre_wear_pct[i] = raw.tyre_wear[i];
            frame.brake_temp_c[i] = raw.brake_temp[i];
        }
        return frame;
    }

    if (buffer.size() == sizeof(RawAcPacket) &&
        std::memcmp(buffer.data(), "ACSM", 4) == 0) {
        RawAcPacket raw{};
        std::memcpy(&raw, buffer.data(), sizeof(RawAcPacket));

        TelemetryFrame frame{};
        frame.rpm = static_cast<float>(std::max(0, raw.rpm));
        frame.max_rpm = static_cast<float>(std::clamp(raw.max_rpm, 1000, 25000));
        frame.gear = convert_ac_gear(raw.gear);
        frame.speed_kmh = std::max(0.0f, raw.speed_kmh);
        frame.fuel_liters = std::max(0.0f, raw.fuel);
        frame.tc = static_cast<uint8_t>(std::clamp(raw.tc, 0, 15));
        frame.abs = static_cast<uint8_t>(std::clamp(raw.abs, 0, 15));
        frame.brake_bias = (raw.brake_bias > 1.0f) ? raw.brake_bias : (raw.brake_bias * 100.0f);
        frame.flag = convert_ac_flag(raw.flag_id);

        for (std::size_t i = 0; i < 4; ++i) {
            frame.tyre_temp_c[i] = raw.tyre_temp[i];
            frame.tyre_press_psi[i] = raw.tyre_press[i];
            frame.tyre_wear_pct[i] = raw.tyre_wear[i];
        }
        return frame;
    }

    if (buffer.size() == sizeof(RawLmuPacket)) {
        RawLmuPacket raw{};
        std::memcpy(&raw, buffer.data(), sizeof(RawLmuPacket));

        if (!std::isfinite(raw.rpm) || raw.rpm < 0.0 || raw.rpm > 30000.0) {
            return std::nullopt;
        }

        TelemetryFrame frame{};
        frame.gear = static_cast<int8_t>(std::clamp(raw.gear, -1, 10));
        frame.rpm = static_cast<float>(raw.rpm);
        frame.max_rpm = static_cast<float>(std::clamp(raw.max_rpm, 1000.0, 25000.0));
        frame.speed_kmh = static_cast<float>(std::max(0.0, raw.speed_kmh));
        frame.fuel_liters = static_cast<float>(std::max(0.0, raw.fuel));
        frame.brake_bias = static_cast<float>(std::clamp(100.0 - raw.rear_bias, 0.0, 100.0));
        frame.ers_pct = std::clamp(raw.soc_pct, 0.0f, 100.0f);
        frame.ers_active = (raw.boost_state > 0);
        frame.drs_active = (raw.flap_act > 0);
        frame.drs_available = (raw.flap_leg > 0);
        frame.tc = raw.tc;
        frame.abs = raw.abs;
        frame.throttle = std::clamp(raw.throttle_pct / 100.0f, 0.0f, 1.0f);
        frame.brake = std::clamp(raw.brake_pct / 100.0f, 0.0f, 1.0f);
        frame.clutch = std::clamp(raw.clutch_pct / 100.0f, 0.0f, 1.0f);

        if (raw.yellow_state == 1 || raw.sector_flag == 1) {
            frame.flag = FiaFlag::Yellow;
        }

        for (std::size_t i = 0; i < 4; ++i) {
            frame.brake_temp_c[i] = raw.brake_temps[i];
        }
        return frame;
    }

    return std::nullopt;
}

} // namespace telemetry::adapters
