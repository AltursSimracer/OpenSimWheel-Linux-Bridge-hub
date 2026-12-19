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

#include <algorithm>
#include <atomic>
#include "adapters/udp_parser.hpp"
#include <cmath>
#include <cstring>

namespace {
std::atomic<int> g_pmr_tail_offset_override{0}; // 0 = Auto, 44 = n-44, 40 = n-40
} // namespace

namespace telemetry::adapters {
void set_pmr_max_rpm_tail_offset(int offset) noexcept {
    if (offset == 40 || offset == 44 || offset == 0) {
        g_pmr_tail_offset_override.store(offset, std::memory_order_relaxed);
    }
}
int get_pmr_max_rpm_tail_offset() noexcept {
    return g_pmr_tail_offset_override.load(std::memory_order_relaxed);
}
} // namespace telemetry::adapters

namespace telemetry::adapters {

namespace {
#pragma pack(push, 1)
struct RawSimPacket {
    uint16_t magic_header;
    uint32_t packet_id;
    float speed_ms;
    float rpm;
    int8_t gear;
    float throttle;
    float brake;
};
#pragma pack(pop)

constexpr uint16_t EXPECTED_MAGIC = 0x5349;

float read_le_f32(std::span<const std::byte> b, std::size_t off) noexcept {
    if (off + 4 > b.size()) return 0.0f;
    uint32_t u = static_cast<uint8_t>(b[off]) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(b[off + 1])) << 8) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(b[off + 2])) << 16) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(b[off + 3])) << 24);
    float val = 0.0f;
    std::memcpy(&val, &u, sizeof(float));
    return val;
}
} // namespace

std::optional<TelemetryFrame> parse_pmr_telemetry_packet(std::span<const std::byte> buffer) {
    auto read_u32 = [&](std::size_t off) noexcept -> uint32_t {
        return static_cast<uint8_t>(buffer[off]) |
               (static_cast<uint32_t>(static_cast<uint8_t>(buffer[off + 1])) << 8) |
               (static_cast<uint32_t>(static_cast<uint8_t>(buffer[off + 2])) << 16) |
               (static_cast<uint32_t>(static_cast<uint8_t>(buffer[off + 3])) << 24);
    };

    // Pacchetto 0x01 (ParticipantRaceState): byte 1 = version, byte 2..5 = participantId (uint32), byte 7 = isPlayer
    static int64_t player_pmr_pid = -1;
    if (buffer.size() >= 10 && static_cast<uint8_t>(buffer[0]) == 0x01) {
        const uint32_t pid = read_u32(2);
        const uint8_t is_player = static_cast<uint8_t>(buffer[7]);
        if (is_player == 1) {
            player_pmr_pid = static_cast<int64_t>(pid);
        }
        return std::nullopt;
    }

    // Pacchetto 0x02 (ParticipantVehicleTelemetry): byte 1 = version, byte 2..5 = participantId (uint32)
    // n-351: gear (int8), n-348: engine_rpm (float), n-40: max_rpm (float)
    const std::size_t n = buffer.size();
    if (n < 400 || static_cast<uint8_t>(buffer[0]) != 0x02) {
        return std::nullopt;
    }

    const int64_t pid = static_cast<int64_t>(read_u32(2));
    if (player_pmr_pid >= 0 && pid != player_pmr_pid) {
        return std::nullopt;
    }

    const std::size_t off_gear = n - 143;
    const std::size_t off_rpm = n - 348;
    const int forced_off = g_pmr_tail_offset_override.load(std::memory_order_relaxed);
    const int8_t gear = static_cast<int8_t>(static_cast<uint8_t>(buffer[off_gear]));
    const float rpm = read_le_f32(buffer, off_rpm);

    // PMR invia in coda i 4 riferimenti motore della specifica vettura:
    // n-52 = idle_rpm, n-48 = led_start_rpm, n-44 = shift_rpm, n-40 = max_rpm
    const float pmr_led_start = read_le_f32(buffer, n - 48);
    const float pmr_shift_rpm = read_le_f32(buffer, n - 44);
    const float pmr_max_rpm   = read_le_f32(buffer, n - 40);

    float max_rpm = (forced_off == 44) ? pmr_shift_rpm : pmr_max_rpm;
    if (max_rpm < 3000.0f || max_rpm > 25000.0f) {
        max_rpm = read_le_f32(buffer, n - 188);
    }
    if (max_rpm < 3000.0f || max_rpm > 25000.0f) {
        max_rpm = 8500.0f;
    }

    // Calcolo diretto della percentuale LED reale della vettura [led_start_rpm .. shift_rpm]
    uint8_t computed_led_pct = 0;
    if (forced_off == 0 &&
        pmr_led_start >= 1000.0f &&
        pmr_shift_rpm > pmr_led_start + 200.0f &&
        pmr_shift_rpm <= 25000.0f) {
        if (rpm >= pmr_led_start) {
            const float norm = std::clamp((rpm - pmr_led_start) / (pmr_shift_rpm - pmr_led_start), 0.0f, 1.0f);
            computed_led_pct = static_cast<uint8_t>(std::lround(1.0f + norm * 99.0f));
        }
    }

    if (!std::isfinite(rpm) || rpm < 0.0f || rpm > 25000.0f || gear < -1 || gear > 10) {
        return std::nullopt;
    }

    TelemetryFrame frame{};
    frame.gear = gear;
    frame.rpm = rpm;
    frame.max_rpm = max_rpm;
    frame.led_pct = computed_led_pct;
    return frame;
}

std::optional<TelemetryFrame> parse_udp_packet(std::span<const std::byte> buffer) {
    if (auto pmr = parse_pmr_telemetry_packet(buffer)) {
        return pmr;
    }

    if (buffer.size() < sizeof(RawSimPacket)) {
        return std::nullopt;
    }

    RawSimPacket raw{};
    std::memcpy(&raw, buffer.data(), sizeof(RawSimPacket));

    if (raw.magic_header != EXPECTED_MAGIC || raw.rpm < 0.0f) {
        return std::nullopt;
    }

    TelemetryFrame frame;
    frame.packet_id = raw.packet_id;
    frame.speed_kmh = raw.speed_ms * 3.6f;
    frame.rpm = raw.rpm;
    frame.gear = raw.gear;
    frame.throttle = raw.throttle;
    frame.brake = raw.brake;

    return frame;
}

} // namespace telemetry::adapters
