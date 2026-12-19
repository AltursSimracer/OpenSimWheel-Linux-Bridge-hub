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

#include "device/wheels/multi_wheel_protocol.hpp"
#include <algorithm>
#include <cmath>

namespace telemetry::device::wheels {

WheelBrand MultiWheelProtocol::detect_from_uevent(std::string_view uev) noexcept {
    // Logitech (VID 046D + PID G29/G920/G923/G Pro)
    if (uev.find("046D") != std::string_view::npos &&
        (uev.find("C24F") != std::string_view::npos ||
         uev.find("C260") != std::string_view::npos ||
         uev.find("C262") != std::string_view::npos ||
         uev.find("C266") != std::string_view::npos ||
         uev.find("C26E") != std::string_view::npos ||
         uev.find("C268") != std::string_view::npos)) {
        return WheelBrand::Logitech;
    }

    // Fanatec (VID 0EB7)
    if (uev.find("0EB7") != std::string_view::npos) {
        return WheelBrand::Fanatec;
    }

    // Moza Racing (VID 346E)
    if (uev.find("346E") != std::string_view::npos) {
        return WheelBrand::Moza;
    }

    // Simagic (VID 3670 oppure STM32 0483 con stringa SIMAGIC)
    if (uev.find("3670") != std::string_view::npos ||
        (uev.find("0483") != std::string_view::npos && uev.find("SIMAGIC") != std::string_view::npos)) {
        return WheelBrand::Simagic;
    }

    return WheelBrand::None;
}

std::string_view MultiWheelProtocol::brand_name(WheelBrand brand) noexcept {
    switch (brand) {
        case WheelBrand::Logitech: return "Logitech G-Series";
        case WheelBrand::Fanatec:  return "Fanatec CSL/ClubSport/Podium";
        case WheelBrand::Moza:     return "Moza Racing";
        case WheelBrand::Simagic:  return "Simagic";
        default:                   return "None";
    }
}

HidReportBuffer MultiWheelProtocol::encode_telemetry(
    WheelBrand brand,
    const TelemetryFrame& frame) noexcept {

    HidReportBuffer out{};
    if (brand == WheelBrand::None) {
        return out;
    }

    double pct = 0.0;
    if (frame.led_pct > 0) {
        pct = std::clamp<double>(frame.led_pct, 0.0, 100.0) / 100.0;
    } else if (frame.max_rpm > 0.0f && frame.rpm > 0.0f) {
        pct = std::clamp(static_cast<double>(frame.rpm) / static_cast<double>(frame.max_rpm), 0.0, 1.0);
    }

    if (brand == WheelBrand::Logitech) {
        // Logitech: 5 coppie simmetriche di LED (bitmask 0x00..0x1F)
        const int pairs = static_cast<int>(std::round(pct * 5.0));
        const uint8_t mask = (pairs > 0) ? static_cast<uint8_t>((1U << pairs) - 1U) : 0x00;
        out.length = 8;
        out.data[0] = 0x00;
        out.data[1] = 0xF8;
        out.data[2] = 0x12;
        out.data[3] = mask;
    } else if (brand == WheelBrand::Fanatec) {
        // Fanatec: 9-LED RevStripe (bitmask a 9 bit)
        const int leds_on = static_cast<int>(std::round(pct * 9.0));
        const uint16_t mask = (leds_on > 0) ? static_cast<uint16_t>((1U << leds_on) - 1U) : 0x00;
        out.length = 8;
        out.data[0] = 0x01;
        out.data[1] = 0xF8;
        out.data[2] = 0x09;
        out.data[3] = static_cast<uint8_t>(mask & 0xFF);
        out.data[4] = static_cast<uint8_t>((mask >> 8) & 0x01);
    } else if (brand == WheelBrand::Moza || brand == WheelBrand::Simagic) {
        // Moza / Simagic: barra 10-LED RGB (bitmask a 10 bit)
        const int leds_on = static_cast<int>(std::round(pct * 10.0));
        const uint16_t mask = (leds_on > 0) ? static_cast<uint16_t>((1U << leds_on) - 1U) : 0x00;
        out.length = 16;
        out.data[0] = 0x01;
        out.data[1] = 0x10;
        out.data[2] = static_cast<uint8_t>(mask & 0xFF);
        out.data[3] = static_cast<uint8_t>((mask >> 8) & 0x03);
    }

    return out;
}

} // namespace telemetry::device::wheels
