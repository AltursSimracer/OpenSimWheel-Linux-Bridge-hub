#pragma once
#include <cstdint>
#include <vector>
#include <array>
#include <cstring>

namespace osw::f1udp {

    #pragma pack(push, 1)

    struct PacketHeader {
        uint16_t m_packetFormat{2020};
        uint8_t  m_gameMajorVersion{1};
        uint8_t  m_gameMinorVersion{0};
        uint8_t  m_packetVersion{1};
        uint8_t  m_packetId{0};
        uint64_t m_sessionUID{123456789ULL};
        float    m_sessionTime{0.0f};
        uint32_t m_frameIdentifier{0};
        uint8_t  m_playerCarIndex{0};
        uint8_t  m_secondaryPlayerCarIndex{0};
    };

    // Packet ID 0: Motion (24 + 1440 = 1464 byte)
    struct PacketMotionData {
        PacketHeader m_header;
        std::array<uint8_t, 1440> m_payload{};
    };

    // Packet ID 1: Session (24 + 227 = 251 byte)
    struct PacketSessionData {
        PacketHeader m_header;
        uint8_t      m_weather{1};
        int8_t       m_trackTemperature{28};
        int8_t       m_airTemperature{22};
        uint8_t      m_totalLaps{60};
        uint16_t     m_trackLength{5793};
        uint8_t      m_sessionType{10};
        int8_t       m_trackId{0};
        uint8_t      m_formula{0};
        uint16_t     m_sessionTimeLeft{1800};
        uint16_t     m_sessionDuration{1800};
        std::array<uint8_t, 214> m_rest{};
    };

    // Packet ID 2: LapData (24 + 1168 = 1192 byte)
    struct PacketLapData {
        PacketHeader m_header;
        std::array<uint8_t, 1168> m_payload{};
    };

    // Packet ID 4: Participants (24 + 1189 = 1213 byte)
    struct PacketParticipantsData {
        PacketHeader m_header;
        std::array<uint8_t, 1189> m_payload{};
    };

    // Packet ID 6: CarTelemetry (24 + 1323 = 1347 byte)
    struct CarTelemetryData {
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
        uint16_t m_engineTemperature{0};
        std::array<float, 4>    m_tyresPressure{0.0f, 0.0f, 0.0f, 0.0f};
        std::array<uint8_t, 4>  m_surfaceType{0, 0, 0, 0};
    };

    struct PacketCarTelemetryData {
        PacketHeader     m_header;
        CarTelemetryData m_carTelemetryData;
        std::array<uint8_t, 1256> m_otherCars{};
        uint32_t         m_buttonStatus{0};
        uint8_t          m_mfdPanelIndex{255};
        uint8_t          m_mfdPanelIndexSecondaryPlayer{255};
        int8_t           m_suggestedGear{0};
    };

    // Packet ID 7: CarStatus (24 + 1320 = 1344 byte)
    struct CarStatusData {
        uint8_t  m_tractionControl{0};
        uint8_t  m_antiLockBrakes{0};
        uint8_t  m_fuelMix{1};
        uint8_t  m_frontBrakeBias{58};
        uint8_t  m_pitLimiterStatus{0};
        float    m_fuelInTank{0.0f};
        float    m_fuelCapacity{100.0f};
        float    m_fuelRemainingLaps{0.0f};
        uint16_t m_maxRPM{8000};
        uint16_t m_idleRPM{1000};
        uint8_t  m_maxGears{8};
        uint8_t  m_drsAllowed{0};
        uint16_t m_drsActivationDistance{0};
        std::array<uint8_t, 4> m_tyresWear{0, 0, 0, 0};
        uint8_t  m_actualTyreCompound{16};
        uint8_t  m_visualTyreCompound{16};
        uint8_t  m_tyresAgeLaps{0};
        std::array<uint8_t, 4> m_tyresDamage{0, 0, 0, 0};
        uint8_t  m_frontLeftWingDamage{0};
        uint8_t  m_frontRightWingDamage{0};
        uint8_t  m_rearWingDamage{0};
        uint8_t  m_drsFault{0};
        uint8_t  m_engineDamage{0};
        uint8_t  m_gearBoxDamage{0};
        int8_t   m_vehicleFiaFlags{0};
        float    m_ersStoreEnergy{0.0f};
        uint8_t  m_ersDeployMode{0};
        float    m_ersHarvestedThisLapMGUK{0.0f};
        float    m_ersHarvestedThisLapMGUH{0.0f};
        float    m_ersDeployedThisLap{0.0f};
    };

    struct PacketCarStatusData {
        PacketHeader  m_header;
        CarStatusData m_carStatusData;
        std::array<uint8_t, 1260> m_otherCars{};
    };

    #pragma pack(pop)

    static_assert(sizeof(PacketHeader) == 24, "PacketHeader deve essere 24 byte");
    static_assert(sizeof(PacketMotionData) == 1464, "PacketMotionData deve essere 1464 byte");
    static_assert(sizeof(PacketSessionData) == 251, "PacketSessionData deve essere 251 byte");
    static_assert(sizeof(PacketLapData) == 1192, "PacketLapData deve essere 1192 byte");
    static_assert(sizeof(PacketParticipantsData) == 1213, "PacketParticipantsData deve essere 1213 byte");
    static_assert(sizeof(PacketCarTelemetryData) == 1347, "PacketCarTelemetryData deve essere 1347 byte");
    static_assert(sizeof(PacketCarStatusData) == 1344, "PacketCarStatusData deve essere 1344 byte");

    template <typename T>
    inline std::vector<uint8_t> to_bytes(const T& pkt) {
        std::vector<uint8_t> buf(sizeof(T));
        std::memcpy(buf.data(), &pkt, sizeof(T));
        return buf;
    }

} // namespace osw::f1udp
