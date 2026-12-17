#pragma once
#include <array>
#include <cstdint>

namespace telemetry {

enum class FiaFlag : uint8_t {
    None = 0,
    Green = 1,
    Yellow = 2,
    Blue = 3,
    Red = 4,
    Black = 5,
    White = 6
};

struct TelemetryFrame {
    // Motore e trasmissione
    float speed_kmh{0.0f};
    float rpm{0.0f};
    float max_rpm{8500.0f};
    int8_t gear{0};              // -1 = R, 0 = N, 1..8 = marce
    uint8_t led_pct{0};          // Se > 0, sovrascrive il calcolo automatico RPM/max_rpm

    // Pedali ed elettronica
    float throttle{0.0f};        // 0.0 - 1.0
    float brake{0.0f};           // 0.0 - 1.0
    float clutch{0.0f};          // 0.0 - 1.0
    uint8_t tc{0};
    uint8_t abs{0};
    float brake_bias{58.0f};

    // ERS / DRS / Bandiere
    float ers_pct{0.0f};
    bool ers_active{false};
    bool drs_active{false};
    bool drs_available{false};
    FiaFlag flag{FiaFlag::None};

    // Carburante
    float fuel_liters{0.0f};
    float lap_distance_m{0.0f};
    float fuel_laps_remaining{0.0f};

    // Gomme (FL, FR, RL, RR) e Freni
    std::array<float, 4> tyre_temp_c{0.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> tyre_press_psi{0.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> tyre_wear_pct{100.0f, 100.0f, 100.0f, 100.0f};
    std::array<float, 4> brake_temp_c{0.0f, 0.0f, 0.0f, 0.0f};

    // Spotter e identificativo pacchetto
    bool spotter_left{false};
    bool spotter_right{false};
    uint32_t packet_id{0};
};

} // namespace telemetry
