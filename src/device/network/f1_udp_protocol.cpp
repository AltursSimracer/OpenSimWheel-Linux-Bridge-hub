#include "device/network/f1_udp_protocol.hpp"
#include "core/bridge_engine.hpp"
#include <algorithm>
#include <cmath>

namespace telemetry::device::network {

F1PacketCarTelemetry F1UdpProtocol::encode_car_telemetry(
    const TelemetryFrame& frame,
    uint32_t frame_id,
    float session_time_sec) noexcept {

    F1PacketCarTelemetry pkt{};
    pkt.m_header.m_packetFormat = 2020;
    pkt.m_header.m_packetId = 6; // Car Telemetry
    pkt.m_header.m_frameIdentifier = frame_id;
    pkt.m_header.m_sessionTime = session_time_sec;

    auto& car = pkt.m_carTelemetryData;
    car.m_speed = static_cast<uint16_t>(std::clamp(std::round(frame.speed_kmh), 0.0f, 65000.0f));
    car.m_throttle = std::clamp(frame.throttle, 0.0f, 1.0f);
    car.m_brake = std::clamp(frame.brake, 0.0f, 1.0f);
    car.m_clutch = static_cast<uint8_t>(std::clamp(std::round(frame.clutch * 100.0f), 0.0f, 100.0f));
    car.m_gear = frame.gear;
    car.m_engineRPM = static_cast<uint16_t>(std::clamp(std::round(frame.rpm), 0.0f, 65000.0f));
    car.m_drs = frame.drs_active ? 1 : 0;

    uint8_t rev_pct = frame.led_pct;
    if (rev_pct == 0 && frame.max_rpm > 0.0f && frame.rpm > 0.0f) {
        rev_pct = static_cast<uint8_t>(std::clamp(std::round((frame.rpm / frame.max_rpm) * 100.0f), 0.0f, 100.0f));
    }
    car.m_revLightsPercent = rev_pct;
    car.m_revLightsBitValue = core::BridgeEngine::compute_rpm_leds(frame.rpm, frame.max_rpm);

    // Ordine F1 UDP: RL(0), RR(1), FL(2), FR(3) — nel nostro frame: FL(0), FR(1), RL(2), RR(3)
    constexpr std::array<std::size_t, 4> f1_wheel_map{2, 3, 0, 1};
    for (std::size_t i = 0; i < 4; ++i) {
        const std::size_t src = f1_wheel_map[i];
        car.m_brakesTemperature[i] = static_cast<uint16_t>(std::clamp(std::round(frame.brake_temp_c[src]), 0.0f, 2000.0f));
        const auto t_temp = static_cast<uint8_t>(std::clamp(std::round(frame.tyre_temp_c[src]), 0.0f, 255.0f));
        car.m_tyresSurfaceTemperature[i] = t_temp;
        car.m_tyresInnerTemperature[i] = t_temp;
        car.m_tyresPressure[i] = frame.tyre_press_psi[src];
    }

    return pkt;
}

F1PacketCarStatus F1UdpProtocol::encode_car_status(
    const TelemetryFrame& frame,
    uint32_t frame_id,
    float session_time_sec) noexcept {

    F1PacketCarStatus pkt{};
    pkt.m_header.m_packetFormat = 2020;
    pkt.m_header.m_packetId = 7; // Car Status
    pkt.m_header.m_frameIdentifier = frame_id;
    pkt.m_header.m_sessionTime = session_time_sec;

    auto& st = pkt.m_carStatusData;
    st.m_tractionControl = frame.tc;
    st.m_antiLockBrakes = frame.abs > 0 ? 1 : 0;
    st.m_frontBrakeBias = static_cast<uint8_t>(std::clamp(std::round(frame.brake_bias), 0.0f, 100.0f));
    st.m_fuelInTank = std::max(0.0f, frame.fuel_liters);
    st.m_fuelRemainingLaps = frame.fuel_laps_remaining;
    st.m_maxRPM = static_cast<uint16_t>(std::clamp(std::round(frame.max_rpm), 1000.0f, 65000.0f));
    st.m_drsAllowed = frame.drs_available ? 1 : 0;

    constexpr std::array<std::size_t, 4> f1_wheel_map{2, 3, 0, 1};
    for (std::size_t i = 0; i < 4; ++i) {
        const float wear = 100.0f - std::clamp(frame.tyre_wear_pct[f1_wheel_map[i]], 0.0f, 100.0f);
        st.m_tyresWear[i] = static_cast<uint8_t>(std::round(wear));
    }

    return pkt;
}

} // namespace telemetry::device::network
