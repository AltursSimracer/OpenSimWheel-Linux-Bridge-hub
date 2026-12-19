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

#include "device/wheels/multi_wheel_hid_device.hpp"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <string>

#ifdef _WIN32
  #include <hidsdi.h>
  #include <setupapi.h>
#else
  #include <errno.h>
  #include <fcntl.h>
  #include <unistd.h>
#endif

namespace telemetry::device::wheels {

MultiWheelHidDevice::~MultiWheelHidDevice() {
    close();
}

std::string_view MultiWheelHidDevice::device_name() const noexcept {
    if (brand_ != WheelBrand::None) {
        return MultiWheelProtocol::brand_name(brand_);
    }
    return "MultiWheel_HID_Auto";
}

bool MultiWheelHidDevice::is_connected() const noexcept {
    return handle_ != INVALID_DEV && brand_ != WheelBrand::None;
}

WheelBrand MultiWheelHidDevice::detected_brand() const noexcept {
    return brand_;
}

void MultiWheelHidDevice::close() noexcept {
    if (handle_ != INVALID_DEV) {
#ifdef _WIN32
        ::CloseHandle(handle_);
#else
        ::close(handle_);
#endif
        handle_ = INVALID_DEV;
    }
    brand_ = WheelBrand::None;
}

bool MultiWheelHidDevice::open() {
    if (is_connected()) {
        return true;
    }

    const auto now = std::chrono::steady_clock::now();
    if (last_open_try_.time_since_epoch().count() != 0 &&
        std::chrono::duration<double>(now - last_open_try_).count() < 3.0) {
        return false;
    }
    last_open_try_ = now;

#ifdef _WIN32
    return false; // Supporto Windows HID estendibile con SetupAPI come PxnHidDevice
#else
    for (int idx = 0; idx < 64; ++idx) {
        const std::string hname = "hidraw" + std::to_string(idx);
        const std::string uev_path = "/sys/class/hidraw/" + hname + "/device/uevent";

        std::ifstream uev(uev_path);
        if (!uev.is_open()) continue;

        std::string txt((std::istreambuf_iterator<char>(uev)), std::istreambuf_iterator<char>());
        std::transform(txt.begin(), txt.end(), txt.begin(), [](unsigned char c) {
            return static_cast<char>(std::toupper(c));
        });

        const WheelBrand detected = MultiWheelProtocol::detect_from_uevent(txt);
        if (detected != WheelBrand::None) {
            const std::string dev_path = "/dev/" + hname;
            const int fd = ::open(dev_path.c_str(), O_RDWR | O_NONBLOCK);
            if (fd >= 0) {
                handle_ = fd;
                brand_ = detected;
                return true;
            }
        }
    }
    return false;
#endif
}

bool MultiWheelHidDevice::send(const TelemetryFrame& frame) {
    const auto now = std::chrono::steady_clock::now();
    if (last_send_time_.time_since_epoch().count() != 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - last_send_time_).count() < 16) {
        return true;
    }
    last_send_time_ = now;

    if (!is_connected() && !open()) {
        return false;
    }

    const auto report = MultiWheelProtocol::encode_telemetry(brand_, frame);
    if (report.length == 0) {
        return false;
    }

#ifdef _WIN32
    DWORD written = 0;
    if (!::WriteFile(handle_, report.data.data(), static_cast<DWORD>(report.length), &written, nullptr)) {
        close();
        return false;
    }
    return true;
#else
    const auto res = ::write(handle_, report.data.data(), report.length);
    if (res < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        close();
        return false;
    }
    return true;
#endif
}

} // namespace telemetry::device::wheels
