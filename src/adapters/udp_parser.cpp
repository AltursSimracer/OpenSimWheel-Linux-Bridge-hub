#include "adapters/udp_parser.hpp"
#include <cmath>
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
    // Pacchetto 0x02 (ParticipantVehicleTelemetry) di Project Motor Racing (~964 byte).
    // La parte iniziale contiene stringhe di lunghezza variabile (nome auto/pilota), mentre il blocco
    // finale (ultimi 220 byte) ha layout binario fisso rispetto alla fine del pacchetto.
    const std::size_t n = buffer.size();
    if (n < 300 || static_cast<uint8_t>(buffer[0]) != 0x02) {
        return std::nullopt;
    }

    const std::size_t off_gear = n - 207;
    const std::size_t off_rpm = n - 204;
    const std::size_t off_max_rpm = n - 164;
    const std::size_t off_speed = n - 144;
    const std::size_t off_thr = n - 132;
    const std::size_t off_brk = n - 128;

    const int8_t gear = static_cast<int8_t>(static_cast<uint8_t>(buffer[off_gear]));
    const float rpm = read_le_f32(buffer, off_rpm);
    float max_rpm = read_le_f32(buffer, off_max_rpm);
    if (max_rpm < 3000.0f || max_rpm > 25000.0f) {
        max_rpm = read_le_f32(buffer, n - 40);
    }
    if (max_rpm < 3000.0f || max_rpm > 25000.0f) {
        max_rpm = 8500.0f;
    }

    if (!std::isfinite(rpm) || rpm < 0.0f || rpm > 25000.0f || gear < -1 || gear > 10) {
        return std::nullopt;
    }

    const float throttle = read_le_f32(buffer, off_thr);
    const float brake = read_le_f32(buffer, off_brk);
    const float speed_ms = read_le_f32(buffer, off_speed);

    TelemetryFrame frame{};
    frame.gear = gear;
    frame.rpm = rpm;
    frame.max_rpm = max_rpm;
    frame.throttle = (std::isfinite(throttle) && throttle >= 0.0f && throttle <= 1.05f) ? throttle : 0.0f;
    frame.brake = (std::isfinite(brake) && brake >= 0.0f && brake <= 1.05f) ? brake : 0.0f;
    frame.speed_kmh = (std::isfinite(speed_ms) && speed_ms >= 0.0f && speed_ms < 140.0f) ? (speed_ms * 3.6f) : 0.0f;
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
