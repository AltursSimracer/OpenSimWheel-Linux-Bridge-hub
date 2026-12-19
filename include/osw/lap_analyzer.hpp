#pragma once
#include <array>
#include <string>
#include <chrono>
#include "osw/dash_state.hpp"

namespace osw {

    class LapAnalyzer {
    public:
        static constexpr int kTraceBins = 200;

        LapAnalyzer();
        void update(DashState& state);

    private:
        void reset_session(const std::string& sim_name);
        void on_lap_completed(const DashState& state, double lap_time_s);
        void append_csv_row(const DashState& state, double lap_time_s, double fuel_used, double max_brake_c, double delta_best);

        std::string current_sim_;
        int last_lap_num_ = -1;
        double lap_start_fuel_ = 0.0;
        double lap_dist_m_ = 0.0;
        double est_track_len_m_ = 4500.0;
        double cur_top_speed_ = 0.0;
        double cur_max_brake_ = 0.0;
        double best_lap_s_ = 0.0;

        std::chrono::steady_clock::time_point last_tick_{};
        bool has_last_tick_ = false;

        std::array<double, kTraceBins> cur_trace_{};
        std::array<double, kTraceBins> best_trace_{};
        bool has_best_trace_ = false;
        std::string csv_path_ = "logs/telemetry_laps.csv";
    };

} // namespace osw
