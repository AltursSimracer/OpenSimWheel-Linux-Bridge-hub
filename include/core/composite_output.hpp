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
#include "device/device_output.hpp"
#include <vector>

namespace telemetry::core {

// Router di uscita multiplo: inoltra ogni frame a tutti i dispositivi registrati
// (es. PXN HID + Multi-Wheel HID + F1 UDP Wi-Fi) senza fermarsi se uno è scollegato
class CompositeOutput : public device::IDeviceOutput {
public:
    void add_output(device::IDeviceOutput& output);

    [[nodiscard]] std::string_view device_name() const noexcept override;
    [[nodiscard]] bool open() override;
    void close() noexcept override;
    [[nodiscard]] bool send(const TelemetryFrame& frame) override;

private:
    std::vector<device::IDeviceOutput*> outputs_;
};

} // namespace telemetry::core
