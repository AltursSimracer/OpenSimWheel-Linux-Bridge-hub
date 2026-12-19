#pragma once
#include <cstdint>

namespace osw::sat {

#pragma pack(push, 1)

struct AccShmPacket {
    char magic[4]{'A', 'C', 'C', 'S'};
    int32_t rpms{0};
    int32_t max_rpm{8500};
    int32_t gear{0};
    float speed_kmh{0.0f};
    float fuel{0.0f};
    float tyre_temp[4]{75.0f, 75.0f, 75.0f, 75.0f};
    float tyre_press[4]{0.0f, 0.0f, 0.0f, 0.0f};
    float tyre_wear[4]{100.0f, 100.0f, 100.0f, 100.0f};
    int32_t tc_level{0};
    int32_t abs_level{0};
    float brake_bias{0.0f};
    float tyre_imo[12]{
        75.0f, 75.0f, 75.0f, 75.0f, 75.0f, 75.0f,
        75.0f, 75.0f, 75.0f, 75.0f, 75.0f, 75.0f
    };
    float water_temp{90.0f};
    float brake_temp[4]{350.0f, 350.0f, 350.0f, 350.0f};
};

struct LmuWheelData {
    float press_psi{0.0f};
    float temp_in{28.0f};
    float temp_mid{28.0f};
    float temp_out{28.0f};
    float life_pct{100.0f};
};

struct LmuShmPacket {
    int32_t gear{0};
    double rpm{0.0};
    double max_rpm{8500.0};
    double speed_kmh{0.0};
    double water_temp{90.0};
    double fuel{0.0};
    double fuel_cap{0.0};
    double rear_bias{0.0};
    double bat_frac{0.0};
    double boost_tq{0.0};
    uint8_t boost_state{0};
    uint8_t tc_val{0};
    uint8_t abs_val{0};
    int8_t yellow_state{0};
    int8_t max_sector_flag{0};
    uint8_t place{0};
    double lap_dist{0.0};
    double best_lap{0.0};
    double last_lap{0.0};
    float soc_pct{0.0f};
    float virt_energy{0.0f};
    uint8_t lap_num{1};
    uint8_t flap_act{0};
    uint8_t flap_leg{0};
    LmuWheelData wheels[4]{};
    float brake_temp[4]{0.0f, 0.0f, 0.0f, 0.0f};
    float throttle_pct{0.0f};
    float brake_pct{0.0f};
    float clutch_pct{0.0f};
};


struct AcSmPacket {
    char magic[4]{'A', 'C', 'S', 'M'};
    int32_t rpm{0};
    int32_t max_rpm{8500};
    float speed_f{0.0f};
    int32_t gear_raw{0};
    float fuel_l{0.0f};
    float max_fuel_l{0.0f};
    int32_t cur_lap_ms{0};
    int32_t last_lap_ms{0};
    int32_t best_lap_ms{0};
    int32_t s1_ms{0};
    int32_t s2_ms{0};
    int32_t current_lap{0};
    int32_t pos{0};
    float lap_progress{0.0f};
    float t_fl{75.0f};
    float t_fr{75.0f};
    float t_rl{75.0f};
    float t_rr{75.0f};
    float air_t{22.0f};
    float track_t{28.0f};
    // Extra 56 byte (totale 140 byte = BASE_SIZE 84 + 56)
    float press[4]{0.0f, 0.0f, 0.0f, 0.0f};
    float wear[4]{100.0f, 100.0f, 100.0f, 100.0f};
    int32_t tc{0};
    int32_t abs{0};
    float brake_bias{0.0f};
    int32_t flag_id{0};
    float kers_charge{0.0f};
    float kers_input{0.0f};
};

struct R3eSmPacket {
    char magic[4]{'R', '3', 'E', 'M'};
    int32_t rpm{0};
    int32_t max_rpm{8500};
    float speed_f{0.0f};
    int32_t gear_raw{0};
    float fuel_l{0.0f};
    float max_fuel_l{0.0f};
    float curr_lap_s{0.0f};
    float last_lap_s{0.0f};
    float best_lap_s{0.0f};
    float s1_s{0.0f};
    float s2_s{0.0f};
    int32_t current_lap{0};
    int32_t pos{0};
    float lap_progress{0.0f};
    float t_fl{75.0f};
    float t_fr{75.0f};
    float t_rl{75.0f};
    float t_rr{75.0f};
    float air_t{22.0f};
    float track_t{28.0f};
    // Extra 48 byte (totale 132 byte = BASE_SIZE 84 + 48)
    float press[4]{0.0f, 0.0f, 0.0f, 0.0f};
    float wear[4]{100.0f, 100.0f, 100.0f, 100.0f};
    int32_t tc{0};
    int32_t abs{0};
    float brake_bias{0.0f};
    int32_t flag_id{0};
};

#pragma pack(pop)

static_assert(sizeof(AccShmPacket) == 152, "AccShmPacket must be 152 bytes");
static_assert(sizeof(LmuShmPacket) == 225, "LmuShmPacket must be 225 bytes");
static_assert(sizeof(AcSmPacket) == 140, "AcSmPacket must be 140 bytes");
static_assert(sizeof(R3eSmPacket) == 132, "R3eSmPacket must be 132 bytes");

} // namespace osw::sat
