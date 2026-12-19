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
#include "pmr_rpm_profiles.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

struct LedBarState {
    uint8_t lit_leds = 0;   // 0..15 (1-5 Verde, 6-10 Giallo, 11-15 Rosso)
    bool shift_flash = false;
    float current_rpm = 0.0f;
    float max_rpm = 0.0f;
};

inline float readFloatLE(const uint8_t* data) {
    float val = 0.0f;
    std::memcpy(&val, data, sizeof(float));
    return val;
}

inline uint32_t readUint32LE(const uint8_t* data) {
    uint32_t val = 0;
    std::memcpy(&val, data, sizeof(uint32_t));
    return val;
}

inline bool decodePmrPacket0x02(
    const uint8_t* buf,
    std::size_t n,
    uint32_t player_participant_id,
    PmrCarClass active_class,
    const PmrTelemetryMapper& mapper,
    float& last_filtered_rpm,
    LedBarState& out_state
) {
    if (!buf || n < 352 || buf[0] != 0x02) {
        return false;
    }

    const uint32_t packet_participant_id = readUint32LE(buf + 2);
    if (packet_participant_id != player_participant_id) {
        return false;
    }

    const PmrRpmProfile& profile = mapper.getEffectiveProfile(active_class);
    if (n < profile.max_rpm_tail_offset + sizeof(float)) {
        return false;
    }

    const float raw_rpm = readFloatLE(buf + (n - 348));
    const float ref_max_rpm = readFloatLE(buf + (n - profile.max_rpm_tail_offset));

    if (ref_max_rpm <= 100.0f || raw_rpm < 0.0f) {
        return false;
    }

    if (std::abs(raw_rpm - last_filtered_rpm) >= profile.deadband_rpm) {
        last_filtered_rpm = raw_rpm;
    }

    const float rpm_ratio = last_filtered_rpm / ref_max_rpm;
    out_state.current_rpm = last_filtered_rpm;
    out_state.max_rpm = ref_max_rpm;

    if (rpm_ratio < profile.start_ratio) {
        out_state.lit_leds = 0;
        out_state.shift_flash = false;
        return true;
    }

    const float span = std::max(0.01f, profile.shift_ratio - profile.start_ratio);
    const float normalized = std::clamp((rpm_ratio - profile.start_ratio) / span, 0.0f, 1.0f);

    out_state.lit_leds = static_cast<uint8_t>(std::lround(1.0f + normalized * 14.0f));
    out_state.shift_flash = (rpm_ratio >= profile.shift_ratio);
    return true;
}
