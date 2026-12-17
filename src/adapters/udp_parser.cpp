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


namespace {
float read_le_f32(std::span<const std::byte> b, std::size_t off) noexcept {
    if (off + 4 > b.size()) return 0.0f;
    uint32_t u = static_cast<uint8_t>(b[off]) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(b[off + 1])) << 8) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(b[off + 2])) << 16) |
                 (static_cast<uint32_t>(static_cast<uint8_t>(b[off + 3])) << 24);
    float val = 0.0f;
    std::memcpy(&val, &u, sizeof(float));
    return val;
}
} // namespace

std::optional<TelemetryFrame> parse_pmr_telemetry_packet(std::span<const std::byte> buffer) {
    // Pacchetto 0x02 (ParticipantVehicleTelemetry) di Project Motor Racing (~964 byte)
    if (buffer.size() < 932 || static_cast<uint8_t>(buffer[0]) != 0x02) {
        return std::nullopt;
    }

    const int8_t gear = static_cast<int8_t>(static_cast<uint8_t>(buffer[757]));
    const float rpm = read_le_f32(buffer, 760);
    float max_rpm = read_le_f32(buffer, 800);
    if (max_rpm < 3000.0f || max_rpm > 25000.0f) {
        max_rpm = read_le_f32(buffer, 924);
    }
    if (max_rpm < 3000.0f || max_rpm > 25000.0f) {
        max_rpm = 8500.0f;
    }

    if (rpm < 0.0f || rpm > 25000.0f || gear < -1 || gear > 10) {
        return std::nullopt;
    }

    const float throttle = read_le_f32(buffer, 832);
    const float brake = read_le_f32(buffer, 836);
    const float speed_ms = read_le_f32(buffer, 820);

    TelemetryFrame frame{};
    frame.gear = gear;
    frame.rpm = rpm;
    frame.max_rpm = max_rpm;
    frame.throttle = (throttle >= 0.0f && throttle <= 1.05f) ? throttle : 0.0f;
    frame.brake = (brake >= 0.0f && brake <= 1.05f) ? brake : 0.0f;
    frame.speed_kmh = (speed_ms >= 0.0f && speed_ms < 140.0f) ? (speed_ms * 3.6f) : 0.0f;
    return frame;
}

std::optional<TelemetryFrame> parse_udp_packet(std::span<const std::byte> buffer) {
    if (auto pmr = parse_pmr_telemetry_packet(buffer)) {
        return pmr;
    }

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
