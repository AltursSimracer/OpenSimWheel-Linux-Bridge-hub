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
#include "device/wheels/multi_wheel_protocol.hpp"
#include <chrono>

#ifdef _WIN32
  #include <windows.h>
#endif

namespace telemetry::device::wheels {

class MultiWheelHidDevice : public IDeviceOutput {
public:
    MultiWheelHidDevice() noexcept = default;
    ~MultiWheelHidDevice() override;

    MultiWheelHidDevice(const MultiWheelHidDevice&) = delete;
    MultiWheelHidDevice& operator=(const MultiWheelHidDevice&) = delete;

    [[nodiscard]] std::string_view device_name() const noexcept override;
    [[nodiscard]] bool open() override;
    void close() noexcept override;
    [[nodiscard]] bool send(const TelemetryFrame& frame) override;

    [[nodiscard]] bool is_connected() const noexcept;
    [[nodiscard]] WheelBrand detected_brand() const noexcept;

private:
#ifdef _WIN32
    using HandleType = HANDLE;
    static inline const HandleType INVALID_DEV = INVALID_HANDLE_VALUE;
#else
    using HandleType = int;
    static constexpr HandleType INVALID_DEV = -1;
#endif

    HandleType handle_{INVALID_DEV};
    WheelBrand brand_{WheelBrand::None};
    std::chrono::steady_clock::time_point last_open_try_{};
    std::chrono::steady_clock::time_point last_send_time_{};
};

} // namespace telemetry::device::wheels
