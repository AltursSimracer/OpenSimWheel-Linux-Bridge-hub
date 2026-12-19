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

#include "core/composite_output.hpp"

namespace telemetry::core {

void CompositeOutput::add_output(device::IDeviceOutput& output) {
    outputs_.push_back(&output);
}

std::string_view CompositeOutput::device_name() const noexcept {
    return "CompositeMultiOutputRouter";
}

bool CompositeOutput::open() {
    bool any_opened = false;
    for (auto* out : outputs_) {
        if (out != nullptr && out->open()) {
            any_opened = true;
        }
    }
    return any_opened;
}

void CompositeOutput::close() noexcept {
    for (auto* out : outputs_) {
        if (out != nullptr) {
            out->close();
        }
    }
}

bool CompositeOutput::send(const TelemetryFrame& frame) {
    bool any_sent = false;
    for (auto* out : outputs_) {
        if (out != nullptr && out->send(frame)) {
            any_sent = true;
        }
    }
    return any_sent;
}

} // namespace telemetry::core
