#pragma once

#include "osw/dash_state.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace osw {

struct CompletedLapRecord {
    int lap_number{0};
    double lap_time_s{0.0};
    double s1_s{0.0};
    double s2_s{0.0};
    double s3_s{0.0};
    int top_speed_kmh{0};
    double fuel_used_l{0.0};
    double avg_tyre_temp_c{0.0};
    bool valid{true};
};

struct SessionTimingSummary {
    std::string sim;
    std::string track;
    std::string car;
    double best_lap_s{0.0};
    double best_s1_s{0.0};
    double best_s2_s{0.0};
    double best_s3_s{0.0};
    double theoretical_best_s{0.0};
    double avg_pace_s{0.0};
    double consistency_pct{0.0};
    int valid_laps_count{0};
    std::vector<CompletedLapRecord> laps;
};

class SessionTimingEngine {
public:
    SessionTimingEngine() = default;

    void reset_session(const std::string& sim, const std::string& track, const std::string& car);
    void update(const DashState& st);

    [[nodiscard]] const SessionTimingSummary& summary() const noexcept { return summary_; }
    [[nodiscard]] std::string to_json() const;
    bool export_csv(const std::filesystem::path& filepath) const;

    [[nodiscard]] static std::string format_lap_time(double seconds);

private:
    SessionTimingSummary summary_{};
    int last_seen_lap_{-1};
    int cur_lap_top_speed_{0};
    double lap_start_fuel_{-1.0};
    double last_s1_capture_{0.0};
    double last_s2_capture_{0.0};
    bool cur_lap_valid_{true};
};

} // namespace osw
