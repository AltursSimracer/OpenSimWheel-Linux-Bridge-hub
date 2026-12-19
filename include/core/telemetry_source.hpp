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
#include <optional>
#include <string_view>

namespace telemetry::core {

class ITelemetrySource {
public:
    virtual ~ITelemetrySource() = default;

    // Nome identificativo della sorgente (es. "ACC_Proton_SHM", "F1_UDP")
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;

    // Inizializza la connessione (apre file mappato /dev/shm o socket UDP)
    [[nodiscard]] virtual bool connect() = 0;

    // Chiude in modo pulito le risorse
    virtual void disconnect() noexcept = 0;

    // Legge l'ultimo frame disponibile senza bloccare (non-blocking)
    [[nodiscard]] virtual std::optional<TelemetryFrame> poll() = 0;
};

} // namespace telemetry::core
