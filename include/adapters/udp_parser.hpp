#pragma once
#include "core/telemetry_frame.hpp"
#include <span>
#include <cstddef>
#include <optional>

namespace telemetry::adapters {

std::optional<TelemetryFrame> parse_udp_packet(std::span<const std::byte> buffer);

} // namespace telemetry::adapters
