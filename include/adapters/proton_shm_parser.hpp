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
