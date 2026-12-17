#pragma once
#include <cstdint>

namespace telemetry {

struct TelemetryFrame {
    float speed_kmh{0.0f};
    float rpm{0.0f};
    int8_t gear{0};
    float throttle{0.0f};
    float brake{0.0f};
    uint32_t packet_id{0};
};

} // namespace telemetry
