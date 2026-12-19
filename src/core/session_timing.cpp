#include "osw/session_timing.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace osw {

std::string SessionTimingEngine::format_lap_time(double seconds) {
    if (seconds <= 0.001 || !std::isfinite(seconds)) {
        return "--:--.---";
    }
    const int total_ms = static_cast<int>(std::llround(seconds * 1000.0));
    const int mins = total_ms / 60000;
    const int secs = (total_ms % 60000) / 1000;
    const int ms   = total_ms % 1000;
    char buf[32];
    if (mins > 0) {
        std::snprintf(buf, sizeof(buf), "%d:%02d.%03d", mins, secs, ms);
    } else {
        std::snprintf(buf, sizeof(buf), "%d.%03d", secs, ms);
    }
    return buf;
}

void SessionTimingEngine::reset_session(const std::string& sim, const std::string& track, const std::string& car) {
    summary_ = SessionTimingSummary{};
    summary_.sim = sim;
    summary_.track = track;
    summary_.car = car;
    last_seen_lap_ = -1;
    cur_lap_top_speed_ = 0;
    lap_start_fuel_ = -1.0;
    last_s1_capture_ = 0.0;
    last_s2_capture_ = 0.0;
    cur_lap_valid_ = true;
}

void SessionTimingEngine::update(const DashState& st) {
    if (st.sim.empty() || st.sim == "In attesa...") return;

    if (summary_.sim != st.sim || (!st.track.empty() && st.track != "default_track" && summary_.track != st.track)) {
        reset_session(st.sim, st.track, st.car);
    }
    if (!st.car.empty() && st.car != "default_car") summary_.car = st.car;

    if (last_seen_lap_ < 0) {
        last_seen_lap_ = st.lap;
        lap_start_fuel_ = st.fuel;
        cur_lap_top_speed_ = st.speed;
        cur_lap_valid_ = st.lap_valid;
        return;
    }

    if (st.speed > cur_lap_top_speed_) cur_lap_top_speed_ = st.speed;
    if (!st.lap_valid) cur_lap_valid_ = false;
    if (st.s1 > 0.1) last_s1_capture_ = st.s1;
    if (st.s2 > 0.1) last_s2_capture_ = st.s2;

    if (st.lap < last_seen_lap_ && st.lap >= 1) {
        reset_session(st.sim, st.track, st.car);
        last_seen_lap_ = st.lap;
        lap_start_fuel_ = st.fuel;
        cur_lap_top_speed_ = st.speed;
        cur_lap_valid_ = st.lap_valid;
        return;
    }

    if (st.lap > last_seen_lap_) {
        const double finished_time = (st.last_lap > 1.0) ? st.last_lap : st.cur_lap;
        if (finished_time > 5.0 && finished_time < 1800.0) {
            CompletedLapRecord rec{};
            rec.lap_number = last_seen_lap_;
            rec.lap_time_s = finished_time;
            rec.s1_s = (last_s1_capture_ > 0.1) ? last_s1_capture_ : st.s1;
            rec.s2_s = (last_s2_capture_ > 0.1) ? last_s2_capture_ : st.s2;
            if (st.s3 > 0.1) {
                rec.s3_s = st.s3;
            } else if (rec.s1_s > 0.1 && rec.s2_s > 0.1 && finished_time > (rec.s1_s + rec.s2_s)) {
                rec.s3_s = finished_time - (rec.s1_s + rec.s2_s);
            }
            rec.top_speed_kmh = cur_lap_top_speed_;
            if (lap_start_fuel_ > 0.0 && st.fuel >= 0.0 && lap_start_fuel_ >= st.fuel) {
                rec.fuel_used_l = lap_start_fuel_ - st.fuel;
            }
            rec.avg_tyre_temp_c = (st.tyre_fl + st.tyre_fr + st.tyre_rl + st.tyre_rr) * 0.25;
            rec.valid = cur_lap_valid_;

            summary_.laps.push_back(rec);

            if (rec.valid) {
                if (summary_.best_lap_s <= 0.0 || rec.lap_time_s < summary_.best_lap_s) {
                    summary_.best_lap_s = rec.lap_time_s;
                }
                if (rec.s1_s > 0.1 && (summary_.best_s1_s <= 0.0 || rec.s1_s < summary_.best_s1_s)) {
                    summary_.best_s1_s = rec.s1_s;
                }
                if (rec.s2_s > 0.1 && (summary_.best_s2_s <= 0.0 || rec.s2_s < summary_.best_s2_s)) {
                    summary_.best_s2_s = rec.s2_s;
                }
                if (rec.s3_s > 0.1 && (summary_.best_s3_s <= 0.0 || rec.s3_s < summary_.best_s3_s)) {
                    summary_.best_s3_s = rec.s3_s;
                }
            }

            if (summary_.best_s1_s > 0.1 && summary_.best_s2_s > 0.1 && summary_.best_s3_s > 0.1) {
                summary_.theoretical_best_s = summary_.best_s1_s + summary_.best_s2_s + summary_.best_s3_s;
            } else {
                summary_.theoretical_best_s = summary_.best_lap_s;
            }

            double sum_valid = 0.0;
            int cnt_valid = 0;
            for (const auto& l : summary_.laps) {
                if (l.valid && l.lap_time_s > 5.0) {
                    sum_valid += l.lap_time_s;
                    ++cnt_valid;
                }
            }
            summary_.valid_laps_count = cnt_valid;
            if (cnt_valid > 0) {
                summary_.avg_pace_s = sum_valid / static_cast<double>(cnt_valid);
                double sq_diff = 0.0;
                for (const auto& l : summary_.laps) {
                    if (l.valid && l.lap_time_s > 5.0) {
                        const double d = l.lap_time_s - summary_.avg_pace_s;
                        sq_diff += d * d;
                    }
                }
                const double stddev = std::sqrt(sq_diff / static_cast<double>(cnt_valid));
                summary_.consistency_pct = std::clamp(100.0 - (stddev / std::max(1.0, summary_.avg_pace_s)) * 100.0, 0.0, 100.0);
            }
        }

        last_seen_lap_ = st.lap;
        lap_start_fuel_ = st.fuel;
        cur_lap_top_speed_ = st.speed;
        last_s1_capture_ = 0.0;
        last_s2_capture_ = 0.0;
        cur_lap_valid_ = st.lap_valid;
    }
}

std::string SessionTimingEngine::to_json() const {
    auto esc = [](const std::string& in) {
        std::string out;
        out.reserve(in.size() + 8);
        for (char c : in) {
            if (c == '"' || c == '\\') out.push_back('\\');
            if (static_cast<unsigned char>(c) >= 0x20) out.push_back(c);
        }
        return out;
    };
    std::ostringstream js;
    char num[192];
    std::snprintf(num, sizeof(num),
        "\"best_lap\":%.3f,\"best_s1\":%.3f,\"best_s2\":%.3f,\"best_s3\":%.3f,"
        "\"theoretical_best\":%.3f,\"avg_pace\":%.3f,\"consistency\":%.1f,\"valid_laps\":%d",
        summary_.best_lap_s, summary_.best_s1_s, summary_.best_s2_s, summary_.best_s3_s,
        summary_.theoretical_best_s, summary_.avg_pace_s, summary_.consistency_pct, summary_.valid_laps_count);

    js << "{\"sim\":\"" << esc(summary_.sim) << "\",\"track\":\"" << esc(summary_.track)
       << "\",\"car\":\"" << esc(summary_.car) << "\"," << num << ",\"laps\":[";

    for (std::size_t i = 0; i < summary_.laps.size(); ++i) {
        const auto& l = summary_.laps[i];
        if (i > 0) js << ",";
        std::snprintf(num, sizeof(num),
            "{\"lap\":%d,\"time\":%.3f,\"s1\":%.3f,\"s2\":%.3f,\"s3\":%.3f,"
            "\"top_speed\":%d,\"fuel_used\":%.2f,\"tyre_avg\":%.1f,\"valid\":%s}",
            l.lap_number, l.lap_time_s, l.s1_s, l.s2_s, l.s3_s,
            l.top_speed_kmh, l.fuel_used_l, l.avg_tyre_temp_c, l.valid ? "true" : "false");
        js << num;
    }
    js << "]}";
    return js.str();
}

bool SessionTimingEngine::export_csv(const std::filesystem::path& filepath) const {
    std::ofstream f(filepath);
    if (!f.is_open()) return false;
    f << "Lap,Time_s,Formatted,S1_s,S2_s,S3_s,TopSpeed_kmh,FuelUsed_L,AvgTyreTemp_C,Valid\n";
    char row[256];
    for (const auto& l : summary_.laps) {
        std::snprintf(row, sizeof(row), "%d,%.3f,%s,%.3f,%.3f,%.3f,%d,%.2f,%.1f,%d\n",
            l.lap_number, l.lap_time_s, format_lap_time(l.lap_time_s).c_str(),
            l.s1_s, l.s2_s, l.s3_s, l.top_speed_kmh, l.fuel_used_l, l.avg_tyre_temp_c, l.valid ? 1 : 0);
        f << row;
    }
    return true;
}

} // namespace osw
