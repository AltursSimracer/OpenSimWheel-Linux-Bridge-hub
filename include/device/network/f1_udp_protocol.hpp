/*
 * OpenSimWheel HUB 2 - Telemetry & Direct Drive Control Suite
 * Copyright (C) 2026 AltursSimracer
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://gnu.org>.
 */

#pragma once
#include "core/telemetry_frame.hpp"
#include <array>
#include <cstdint>

namespace telemetry::device::network {

#pragma pack(push, 1)

struct F1PacketHeader {
    uint16_t m_packetFormat{2020};
    uint8_t  m_gameMajorVersion{1};
    uint8_t  m_gameMinorVersion{0};
    uint8_t  m_packetVersion{1};
    uint8_t  m_packetId{0};
    uint64_t m_sessionUID{123456789ULL};
    float    m_sessionTime{0.0f};
    uint32_t m_frameIdentifier{0};
    uint8_t  m_playerCarIndex{0};
    uint8_t  m_secondaryPlayerCarIndex{255};
};
static_assert(sizeof(F1PacketHeader) == 24, "F1PacketHeader deve essere 24 byte");

struct F1CarTelemetryData {
    uint16_t m_speed{0};
    float    m_throttle{0.0f};
    float    m_steer{0.0f};
    float    m_brake{0.0f};
    uint8_t  m_clutch{0};
    int8_t   m_gear{0};
    uint16_t m_engineRPM{0};
    uint8_t  m_drs{0};
    uint8_t  m_revLightsPercent{0};
    uint16_t m_revLightsBitValue{0};
    std::array<uint16_t, 4> m_brakesTemperature{320, 320, 340, 340};
    std::array<uint8_t, 4>  m_tyresSurfaceTemperature{0, 0, 0, 0};
    std::array<uint8_t, 4>  m_tyresInnerTemperature{0, 0, 0, 0};
    uint16_t m_engineTemperature{90};
    std::array<float, 4>    m_tyresPressure{0.0f, 0.0f, 0.0f, 0.0f};
    std::array<uint8_t, 4>  m_surfaceType{0, 0, 0, 0};
};
static_assert(sizeof(F1CarTelemetryData) == 60, "F1CarTelemetryData deve essere 60 byte");

struct F1PacketCarTelemetry {
    F1PacketHeader     m_header{};
    F1CarTelemetryData m_carTelemetryData{};
    std::array<uint8_t, 1256> m_otherCars{};
    uint32_t           m_buttonStatus{0};
    uint8_t            m_mfdPanelIndex{255};
    uint8_t            m_mfdPanelIndexSecondaryPlayer{255};
    int8_t             m_suggestedGear{0};
};
static_assert(sizeof(F1PacketCarTelemetry) == 1347, "F1PacketCarTelemetry deve essere 1347 byte");

struct F1CarStatusData {
    uint8_t  m_tractionControl{0};
    uint8_t  m_antiLockBrakes{0};
    uint8_t  m_fuelMix{1};
    uint8_t  m_frontBrakeBias{58};
    uint8_t  m_pitLimiterStatus{0};
    float    m_fuelInTank{0.0f};
    float    m_fuelCapacity{100.0f};
    float    m_fuelRemainingLaps{0.0f};
    uint16_t m_maxRPM{8500};
    uint16_t m_idleRPM{1000};
    uint8_t  m_maxGears{8};
    uint8_t  m_drsAllowed{0};
    uint16_t m_drsActivationDistance{0};
    std::array<uint8_t, 4> m_tyresWear{0, 0, 0, 0};
    uint8_t  m_actualTyreCompound{16};
    uint8_t  m_visualTyreCompound{16};
    uint8_t  m_tyresAgeLaps{0};
    std::array<uint8_t, 4> m_tyresDamage{0, 0, 0, 0};
    std::array<uint8_t, 1284> m_rest{};
};
static_assert(sizeof(F1CarStatusData) == 1320, "F1CarStatusData deve essere 1320 byte");

struct F1PacketCarStatus {
    F1PacketHeader  m_header{};
    F1CarStatusData m_carStatusData{};
};
static_assert(sizeof(F1PacketCarStatus) == 1344, "F1PacketCarStatus deve essere 1344 byte");

#pragma pack(pop)

class F1UdpProtocol {
public:
    [[nodiscard]] static F1PacketCarTelemetry encode_car_telemetry(
        const TelemetryFrame& frame,
        uint32_t frame_id,
        float session_time_sec) noexcept;

    [[nodiscard]] static F1PacketCarStatus encode_car_status(
        const TelemetryFrame& frame,
        uint32_t frame_id,
        float session_time_sec) noexcept;
};

} // namespace telemetry::device::network
