#include "adapters/udp_parser.hpp"
#include <cstring>

namespace telemetry::adapters {

namespace {
#pragma pack(push, 1)
struct RawSimPacket {
    uint16_t magic_header;
    uint32_t packet_id;
    float speed_ms;
    float rpm;
    int8_t gear;
    float throttle;
    float brake;
};
#pragma pack(pop)

constexpr uint16_t EXPECTED_MAGIC = 0x5349;
} // namespace

std::optional<TelemetryFrame> parse_udp_packet(std::span<const std::byte> buffer) {
    if (buffer.size() < sizeof(RawSimPacket)) {
        return std::nullopt;
    }

    RawSimPacket raw{};
    std::memcpy(&raw, buffer.data(), sizeof(RawSimPacket));

    if (raw.magic_header != EXPECTED_MAGIC || raw.rpm < 0.0f) {
        return std::nullopt;
    }

    TelemetryFrame frame;
    frame.packet_id = raw.packet_id;
    frame.speed_kmh = raw.speed_ms * 3.6f;
    frame.rpm = raw.rpm;
    frame.gear = raw.gear;
    frame.throttle = raw.throttle;
    frame.brake = raw.brake;

    return frame;
}

} // namespace telemetry::adapters
