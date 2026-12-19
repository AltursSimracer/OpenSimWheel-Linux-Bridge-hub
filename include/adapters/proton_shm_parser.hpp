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
#include <optional>
#include <span>

namespace telemetry::adapters {

class ProtonShmParser {
public:
    // Decodifica automaticamente i pacchetti UDP inviati dai sender Proton/Wine:
    // - ACC ("ACCS", 152 byte, porta 9001)
    // - AC / ACE ("ACSM", 204 byte, porte 9003 / 9007)
    // - LMU / rF2 (232 byte, porta 9005)
    [[nodiscard]] static std::optional<TelemetryFrame> parse(std::span<const std::byte> buffer) noexcept;
};

} // namespace telemetry::adapters
