#pragma once
#include <string>
#include <array>
#include <vector>
#include <cstdint>
#include "DeltaTracker.hpp"

namespace osw {

struct StandingsEntry {
    int pos{1};
    std::string driver;
    std::string car;
    int lap{1};
    double best_lap{0.0};
    double last_lap{0.0};
};

struct DashState {
    std::string sim{"In attesa..."};
    std::string track{"default_track"};
    std::string car{"default_car"};
    std::string car_class{""};
    int rpm{0};
    int max_rpm{8500};
    int speed{0};
    std::string gear{"N"};
    int led_pct{0};

    double fuel{0.0};
    double fuel_cap{100.0};
    double fuel_laps{0.0};
    double delta_t{0.0};
    double brake_fl{0.0};
    double brake_fr{0.0};
    double brake_rl{0.0};
    double brake_rr{0.0};
    int brake_warn{0};
    int top_speed{0};
    double throttle{0.0};
    double brake{0.0};
    double clutch{0.0};
    double fuel_per_lap{0.0};

    int tc{0};
    int abs{0};
    double bias{58.0};
    double brake_bias{58.0};
    std::string flag{"none"};

    double ers{0.0};
    int ers_active{0};
    int ers_charging{0};
    int ers_mode{0};

    bool pxn_manual_active{false};
    bool pxn_manual_tc_on{false};
    bool pxn_manual_abs_on{false};
    bool pxn_manual_bb_on{false};
    bool pxn_manual_drs_on{false};
    int pxn_manual_tc{2};
    int pxn_manual_abs{1};
    double pxn_manual_bb{56.5};
    int pxn_manual_drs{0};

    int drs{0};
    int drs_avail{0};
    int engine_temp{0};

    int spotter_left{0};
    int spotter_right{0};
    double gap_ahead{0.0};
    double gap_behind{0.0};

    double tyre_fl{0.0}, tyre_fr{0.0}, tyre_rl{0.0}, tyre_rr{0.0};
    bool has_imo{false};
    std::array<double, 3> tyre_fl_imo{0.0, 0.0, 0.0};
    std::array<double, 3> tyre_fr_imo{0.0, 0.0, 0.0};
    std::array<double, 3> tyre_rl_imo{0.0, 0.0, 0.0};
    std::array<double, 3> tyre_rr_imo{0.0, 0.0, 0.0};
    std::array<double, 4> tyre_press{0.0, 0.0, 0.0, 0.0};
    std::array<double, 4> tyre_wear{100.0, 100.0, 100.0, 100.0};

    double cur_lap{0.0};
    double best_lap{0.0};
    double last_lap{0.0};
    double predicted_lap{0.0};
    bool predicted_valid{true};
    double lap_dist{0.0};
    double lap_progress{0.0};
    bool lap_valid{true};
    bool in_pit{false};

    double s1{0.0};
    double s2{0.0};
    double s3{0.0};
    int lap{1};
    int pos{1};
    std::vector<StandingsEntry> standings;

    DeltaResult delta_last{};
    DeltaResult delta_best{};
    DeltaResult delta_ext{};

    uint64_t packets{0};
    double last_ts{0.0};
    double hz{0.0};
};

} // namespace osw
