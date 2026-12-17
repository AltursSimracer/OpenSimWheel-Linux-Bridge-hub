#include "core/bridge_engine.hpp"
#include <algorithm>
#include <cmath>

namespace telemetry::core {

BridgeEngine::BridgeEngine(ITelemetrySource& source, device::IDeviceOutput& output) noexcept
    : source_(source), output_(output) {}

uint16_t BridgeEngine::compute_rpm_leds(float rpm, float max_rpm) noexcept {
    if (max_rpm <= 0.0f || rpm <= 0.0f) {
        return 0;
    }
    const float ratio = std::clamp(rpm / max_rpm, 0.0f, 1.0f);
    const auto active_leds = static_cast<uint8_t>(std::round(ratio * 16.0f));
    if (active_leds == 0) return 0;
    if (active_leds >= 16) return 0xFFFF;
    return static_cast<uint16_t>((1U << active_leds) - 1U);
}

bool BridgeEngine::tick() {
    const auto frame = source_.poll();
    if (!frame.has_value()) {
        return false;
    }

    device::OswCommand cmd;
    cmd.is_connected = true;
    cmd.speed_kmh = frame->speed_kmh;
    cmd.gear_display = static_cast<uint8_t>(std::max<int8_t>(0, frame->gear));
    cmd.rpm_leds_mask = compute_rpm_leds(frame->rpm, max_rpm_);

    return output_.send(cmd);
}

} // namespace telemetry::core
