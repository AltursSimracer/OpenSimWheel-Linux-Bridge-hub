#pragma once
#include "core/telemetry_frame.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace telemetry::adapters {

enum class ExtraSimHint : uint8_t {
    Auto = 0,
    CodemastersRally = 1, // Dirt Rally 2.0 / EA Sports WRC (264 byte, UDP 20777)
    OutGauge = 2,         // BeamNG.drive / Live for Speed (92/96 byte, UDP 4444)
    SmsUdp = 3,           // Automobilista 2 / Project CARS 2 (UDP 5606)
    ScsTruck = 4          // Euro Truck Simulator 2 / ATS (UDP 9011)
};

class ExtraSimParser {
public:
    ExtraSimParser() noexcept = default;

    [[nodiscard]] std::optional<TelemetryFrame> parse(
        const uint8_t* data,
        std::size_t size,
        ExtraSimHint hint = ExtraSimHint::Auto);

    [[nodiscard]] const std::string& detected_simulator() const noexcept { return detected_sim_; }

private:
    std::string detected_sim_{"ExtraSim"};
};

} // namespace telemetry::adapters
