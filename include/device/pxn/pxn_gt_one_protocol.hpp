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
#include <array>
#include <cstdint>

namespace telemetry::device::pxn {

struct RgbColor {
    uint8_t r{0};
    uint8_t g{0};
    uint8_t b{0};

    constexpr bool operator==(const RgbColor&) const noexcept = default;
};

struct PxnLedReports {
    std::array<uint8_t, 64> rpm_bar{};
    std::array<uint8_t, 64> buttons_bank1{}; // Primi 12 pulsanti
    std::array<uint8_t, 64> buttons_bank2{}; // Ultimi 6 pulsanti
    RgbColor button_color{};
};

class PxnGtOneProtocol {
public:
    static constexpr uint16_t VENDOR_ID = 0x36E6;
    static constexpr uint16_t PRODUCT_ID_VD10 = 0x4003;

    // Pacchetti di inizializzazione e mantenimento connessione (63/64 byte)
    [[nodiscard]] static std::array<uint8_t, 63> make_simhub_mode_packet(bool enable) noexcept;
    [[nodiscard]] static std::array<uint8_t, 63> make_keepalive_packet() noexcept;
    [[nodiscard]] static std::array<std::array<uint8_t, 64>, 3> make_unlock_sequence() noexcept;

    // Genera i report HID aggiornati in base al frame telemetrico e al contatore frame
    [[nodiscard]] static PxnLedReports encode_telemetry(
        const TelemetryFrame& frame,
        uint32_t frame_counter,
        uint64_t elapsed_ms,
        uint8_t shift_threshold_pct = 94,
        uint8_t start_threshold_pct = 40) noexcept;
};

} // namespace telemetry::device::pxn
