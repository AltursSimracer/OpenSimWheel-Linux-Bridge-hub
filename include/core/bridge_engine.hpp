#pragma once
#include "core/telemetry_source.hpp"
#include "device/device_output.hpp"
#include <cstdint>

namespace telemetry::core {

class BridgeEngine {
public:
    BridgeEngine(ITelemetrySource& source, device::IDeviceOutput& output) noexcept;

    bool tick();
    [[nodiscard]] static uint16_t compute_rpm_leds(float rpm, float max_rpm) noexcept;

private:
    ITelemetrySource& source_;
    device::IDeviceOutput& output_;
};

} // namespace telemetry::core
