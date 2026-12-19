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
#include <span>
#include <string_view>

namespace telemetry::device::wheels {

enum class WheelBrand : uint8_t {
    None = 0,
    Logitech = 1,
    Fanatec = 2,
    Moza = 3,
    Simagic = 4
};

struct HidReportBuffer {
    std::array<uint8_t, 16> data{};
    std::size_t length{0};

    [[nodiscard]] std::span<const uint8_t> view() const noexcept {
        return {data.data(), length};
    }
};

class MultiWheelProtocol {
public:
    // Riconosce la marca dal testo maiuscolo del file /sys/class/hidraw/hidrawX/device/uevent
    [[nodiscard]] static WheelBrand detect_from_uevent(std::string_view uppercase_uevent) noexcept;
    [[nodiscard]] static std::string_view brand_name(WheelBrand brand) noexcept;

    // Genera il pacchetto HID esatto per la marca rilevata
    [[nodiscard]] static HidReportBuffer encode_telemetry(
        WheelBrand brand,
        const TelemetryFrame& frame) noexcept;
};

} // namespace telemetry::device::wheels
