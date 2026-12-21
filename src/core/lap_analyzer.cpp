#include "osw/user_paths.hpp"
#include "osw/lap_analyzer.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <ctime>
#include <filesystem>

namespace osw {

    LapAnalyzer::LapAnalyzer() {
        cur_trace_.fill(-1.0);
        best_trace_.fill(-1.0);
        std::error_code ec;
        const auto logs_dir = osw::paths::user_data_dir() / "logs"; std::filesystem::create_directories(logs_dir, ec);
    }

    void LapAnalyzer::reset_session(const std::string& sim_name) {
        current_sim_ = sim_name;
        last_lap_num_ = -1;
        lap_start_fuel_ = 0.0;
        lap_dist_m_ = 0.0;
        est_track_len_m_ = 4500.0;
        cur_top_speed_ = 0.0;
        cur_max_brake_ = 0.0;
        best_lap_s_ = 0.0;
        has_best_trace_ = false;
        cur_trace_.fill(-1.0);
        best_trace_.fill(-1.0);
    }

    void LapAnalyzer::append_csv_row(const DashState& state, double lap_time_s, double fuel_used, double max_brake_c, double delta_best) {
        std::error_code ec;
        const auto logs_dir = osw::paths::user_data_dir() / "logs"; std::filesystem::create_directories(logs_dir, ec);
        bool write_header = !std::filesystem::exists(csv_path_, ec) || std::filesystem::file_size(csv_path_, ec) == 0;
        std::ofstream out(csv_path_, std::ios::app);
        if (!out.is_open()) return;

        if (write_header) {
            out << "Timestamp,Simulator,Lap,LapTime_s,S1_s,S2_s,S3_s,TopSpeed_kmh,FuelUsed_L,AvgTyreTemp_C,MaxBrakeTemp_C,DeltaBest_s\n";
        }
        std::time_t now_c = std::time(nullptr);
        std::tm tm_local{};
#ifdef _WIN32
        localtime_s(&tm_local, &now_c);
#else
        localtime_r(&now_c, &tm_local);
#endif
        char ts_buf[32]{};
        std::strftime(ts_buf, sizeof(ts_buf), "%Y-%m-%d %H:%M:%S", &tm_local);

        double avg_tyre = (state.tyre_fl + state.tyre_fr + state.tyre_rl + state.tyre_rr) * 0.25;
        out << ts_buf << ","
            << "\"" << (state.sim.empty() ? "UNKNOWN" : state.sim) << "\","
            << std::max(1, state.lap - 1) << ","
            << std::fixed << std::setprecision(3) << lap_time_s << ","
            << state.s1 << ","
            << state.s2 << ","
            << state.s3 << ","
            << std::setprecision(1) << cur_top_speed_ << ","
            << std::setprecision(2) << std::max(0.0, fuel_used) << ","
            << std::setprecision(1) << avg_tyre << ","
            << std::setprecision(1) << max_brake_c << ","
            << std::setprecision(3) << delta_best << "\n";
    }

    void LapAnalyzer::on_lap_completed(const DashState& state, double lap_time_s) {
        if (lap_time_s < 25.0 || lap_time_s > 900.0) return;
        double fuel_used = (lap_start_fuel_ > state.fuel && (lap_start_fuel_ - state.fuel) < 25.0)
            ? (lap_start_fuel_ - state.fuel) : 0.0;
        double delta_best = (best_lap_s_ > 1.0) ? (lap_time_s - best_lap_s_) : 0.0;

        append_csv_row(state, lap_time_s, fuel_used, cur_max_brake_, delta_best);

        if (state.lap_valid && (best_lap_s_ <= 1.0 || lap_time_s < best_lap_s_)) {
            best_lap_s_ = lap_time_s;
            // Interpolazione lineare tra punti campionati (evita gradini piatti se la pista e' piu lunga della stima iniziale)
            std::array<double, kTraceBins> filled{};
            filled.fill(0.0);
            int prev_idx = -1;
            double prev_val = 0.0;
            for (int i = 0; i < kTraceBins; ++i) {
                const double v = cur_trace_[static_cast<std::size_t>(i)];
                if (v >= 0.0) {
                    if (prev_idx < 0) {
                        for (int j = 0; j <= i; ++j) {
                            const double t = (i > 0) ? (static_cast<double>(j) / static_cast<double>(i)) : 1.0;
                            filled[static_cast<std::size_t>(j)] = v * t;
                        }
                    } else {
                        const int span = i - prev_idx;
                        for (int j = prev_idx + 1; j <= i; ++j) {
                            const double t = static_cast<double>(j - prev_idx) / static_cast<double>(span);
                            filled[static_cast<std::size_t>(j)] = prev_val + (v - prev_val) * t;
                        }
                    }
                    prev_idx = i;
                    prev_val = v;
                }
            }
            if (prev_idx >= 0 && prev_idx < kTraceBins - 1) {
                const int span = kTraceBins - prev_idx;
                for (int j = prev_idx + 1; j < kTraceBins; ++j) {
                    const double t = static_cast<double>(j - prev_idx) / static_cast<double>(span);
                    filled[static_cast<std::size_t>(j)] = prev_val + (lap_time_s - prev_val) * t;
                }
            }
            best_trace_ = filled;
            has_best_trace_ = true;
        }
    }

    void LapAnalyzer::update(DashState& state) {
        auto now = std::chrono::steady_clock::now();
        double dt = 0.0;
        if (has_last_tick_) {
            dt = std::chrono::duration<double>(now - last_tick_).count();
            if (dt < 0.0 || dt > 1.0) dt = 0.0;
        }
        last_tick_ = now;
        has_last_tick_ = true;

        if (!state.sim.empty() && state.sim != current_sim_) {
            reset_session(state.sim);
        }

        // Controllo finestra termica freni
        double max_b = std::max({state.brake_fl, state.brake_fr, state.brake_rl, state.brake_rr});
        if (max_b > cur_max_brake_) cur_max_brake_ = max_b;
        if (max_b > 720.0) state.brake_warn = 2;       // Surriscaldamento freni
        else if (max_b > 10.0 && max_b < 200.0) state.brake_warn = 1; // Freni freddi
        else state.brake_warn = 0;

        if (state.speed > cur_top_speed_) cur_top_speed_ = static_cast<double>(state.speed);
        state.top_speed = static_cast<int>(std::round(cur_top_speed_));

        if (last_lap_num_ >= 1 && state.lap >= 1 && state.lap < last_lap_num_) {
            last_lap_num_ = state.lap;
            lap_start_fuel_ = state.fuel;
            lap_dist_m_ = (state.lap_dist > 1.0) ? state.lap_dist : 0.0;
            cur_top_speed_ = 0.0;
            cur_max_brake_ = 0.0;
            cur_trace_.fill(-1.0);
        } else if (last_lap_num_ < 0 && state.lap >= 1) {
            last_lap_num_ = state.lap;
            lap_start_fuel_ = state.fuel;
        } else if (state.lap > last_lap_num_ && last_lap_num_ >= 1) {
            double completed_t = (state.last_lap > 25.0) ? state.last_lap : state.cur_lap;
            if (lap_dist_m_ > 800.0 && std::abs(lap_dist_m_ - est_track_len_m_) > 10.0) {
                const double old_len = std::max(1000.0, est_track_len_m_);
                est_track_len_m_ = lap_dist_m_;
                std::array<double, kTraceBins> rescaled{};
                rescaled.fill(-1.0);
                for (int i = 0; i < kTraceBins; ++i) {
                    const double v = cur_trace_[static_cast<std::size_t>(i)];
                    if (v >= 0.0) {
                        const double real_m = (static_cast<double>(i) / kTraceBins) * old_len;
                        const int new_bin = std::clamp(static_cast<int>((real_m / est_track_len_m_) * kTraceBins), 0, kTraceBins - 1);
                        rescaled[static_cast<std::size_t>(new_bin)] = v;
                    }
                }
                cur_trace_ = rescaled;
            }
            on_lap_completed(state, completed_t);

            last_lap_num_ = state.lap;
            lap_start_fuel_ = state.fuel;
            lap_dist_m_ = 0.0;
            cur_top_speed_ = 0.0;
            cur_max_brake_ = 0.0;
            cur_trace_.fill(-1.0);
        }

        if (state.lap_dist > 1.0) {
            lap_dist_m_ = state.lap_dist;
        } else if (state.speed > 5 && dt > 0.0) {
            lap_dist_m_ += (static_cast<double>(state.speed) / 3.6) * dt;
        }

        if (state.cur_lap > 0.1) {
            double frac = std::clamp(lap_dist_m_ / std::max(1000.0, est_track_len_m_), 0.0, 0.995);
            int bin = std::clamp(static_cast<int>(frac * kTraceBins), 0, kTraceBins - 1);
            if (cur_trace_[static_cast<std::size_t>(bin)] < 0.0) cur_trace_[static_cast<std::size_t>(bin)] = state.cur_lap;

            if (has_best_trace_ && best_trace_[static_cast<std::size_t>(bin)] > 0.05) {
                state.delta_t = std::clamp(state.cur_lap - best_trace_[static_cast<std::size_t>(bin)], -30.0, 30.0);
            } else {
                state.delta_t = 0.0;
            }
        } else {
            state.delta_t = 0.0;
        }
    }

} // namespace osw
