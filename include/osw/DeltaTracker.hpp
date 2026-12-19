#pragma once
#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace osw {

enum class DeltaReason {
    None,
    Lap1RecordingRef,
    PitLaneActive,
    CurrentLapInvalid,
    PrevLapInvalid,
    PrevLapWasPit,
    NoExternalRefLoaded,
    WaitingForValidLap,
    DistanceOutOfRange
};

inline const char* reason_to_str(DeltaReason r) {
    switch (r) {
        case DeltaReason::Lap1RecordingRef:    return "LAP_1_RECORDING_REF";
        case DeltaReason::PitLaneActive:       return "PIT_LANE_ACTIVE";
        case DeltaReason::CurrentLapInvalid:   return "CURRENT_LAP_INVALID";
        case DeltaReason::PrevLapInvalid:      return "PREV_LAP_INVALID";
        case DeltaReason::PrevLapWasPit:       return "PREV_LAP_WAS_PIT";
        case DeltaReason::NoExternalRefLoaded: return "NO_EXTERNAL_REF_LOADED";
        case DeltaReason::DistanceOutOfRange:  return "DISTANCE_OUT_OF_RANGE";
        default:                               return "WAITING_FOR_VALID_LAP";
    }
}

struct DeltaResult {
    bool available = false;
    std::optional<double> value = std::nullopt;
    int ref_lap = 0;
    double ref_total_time = 0.0;
    DeltaReason reason = DeltaReason::WaitingForValidLap;
};

struct LapTrace {
    int lap_number = 0;
    double total_time = 0.0;
    bool is_external = false;
    std::vector<double> distances;
    std::vector<double> times;

    void add_point(double dist, double t) {
        if (distances.empty() || dist > distances.back()) {
            distances.push_back(dist);
            times.push_back(t);
        }
    }

    [[nodiscard]] std::optional<double> time_at_distance(double target_dist) const {
        if (distances.empty()) return std::nullopt;
        if (target_dist <= distances.front()) return times.front();
        if (target_dist >= distances.back()) return times.back();

        auto it = std::lower_bound(distances.begin(), distances.end(), target_dist);
        std::size_t idx = static_cast<std::size_t>(std::distance(distances.begin(), it));

        double d0 = distances[idx - 1], d1 = distances[idx];
        double t0 = times[idx - 1],     t1 = times[idx];
        if (d1 == d0) return t0;

        double ratio = (target_dist - d0) / (d1 - d0);
        return t0 + ratio * (t1 - t0);
    }
};

class DeltaTracker {
public:
    void set_external_reference(LapTrace trace) {
        trace.is_external = true;
        external_ref_ = std::move(trace);
    }

    void reset_session() {
        current_lap_ = 0;
        current_trace_.reset();
        last_valid_.reset();
        session_best_.reset();
        prev_status_ = PrevStatus::None;
    }

    void update(int lap_num, double dist, double curr_time, double last_lap_time,
                bool is_valid, bool is_pit,
                DeltaResult& out_last, DeltaResult& out_best, DeltaResult& out_ext,
                double& out_predicted_lap) {
        if (lap_num > current_lap_) {
            on_lap_completed(last_lap_time, is_valid, is_pit);
            current_lap_ = lap_num;
            current_trace_ = LapTrace{lap_num, 0.0, false, {}, {}};
        }

        if (current_trace_ && !is_pit && is_valid) {
            current_trace_->add_point(dist, curr_time);
        }

        out_last = compute_one(last_valid_,   lap_num, dist, curr_time, is_valid, is_pit, false);
        out_best = compute_one(session_best_, lap_num, dist, curr_time, is_valid, is_pit, false);
        out_ext  = compute_one(external_ref_, lap_num, dist, curr_time, is_valid, is_pit, true);

        out_predicted_lap = 0.0;
        if (session_best_ && session_best_->total_time > 0.0 && !is_pit) {
            if (auto ref_t = session_best_->time_at_distance(dist)) {
                out_predicted_lap = std::round((session_best_->total_time + (curr_time - *ref_t)) * 1000.0) / 1000.0;
            }
        }
    }

    [[nodiscard]] double last_valid_time() const { return last_valid_ ? last_valid_->total_time : 0.0; }
    [[nodiscard]] double session_best_time() const { return session_best_ ? session_best_->total_time : 0.0; }

private:
    enum class PrevStatus { None, Valid, Invalid, Pit };

    int current_lap_ = 0;
    PrevStatus prev_status_ = PrevStatus::None;
    std::optional<LapTrace> current_trace_;
    std::optional<LapTrace> last_valid_;
    std::optional<LapTrace> session_best_;
    std::optional<LapTrace> external_ref_;

    void on_lap_completed(double last_time, bool was_valid, bool was_pit) {
        if (!current_trace_ || last_time <= 0.0) return;
        if (was_pit)   { prev_status_ = PrevStatus::Pit;     return; }
        if (!was_valid){ prev_status_ = PrevStatus::Invalid; return; }

        current_trace_->total_time = last_time;
        prev_status_ = PrevStatus::Valid;
        last_valid_ = *current_trace_;

        if (!session_best_ || last_time < session_best_->total_time) {
            session_best_ = *current_trace_;
        }
    }

    [[nodiscard]] DeltaResult compute_one(const std::optional<LapTrace>& ref, int lap_num,
                                          double dist, double curr_time,
                                          bool is_valid, bool is_pit, bool is_ext) const {
        if (is_pit)    return {false, std::nullopt, 0, 0.0, DeltaReason::PitLaneActive};
        if (!is_valid) return {false, std::nullopt, 0, 0.0, DeltaReason::CurrentLapInvalid};

        if (!ref) {
            DeltaReason r = DeltaReason::WaitingForValidLap;
            if (is_ext) r = DeltaReason::NoExternalRefLoaded;
            else if (lap_num == 1) r = DeltaReason::Lap1RecordingRef;
            else if (prev_status_ == PrevStatus::Invalid) r = DeltaReason::PrevLapInvalid;
            else if (prev_status_ == PrevStatus::Pit)     r = DeltaReason::PrevLapWasPit;
            return {false, std::nullopt, 0, 0.0, r};
        }

        auto ref_t = ref->time_at_distance(dist);
        if (!ref_t) return {false, std::nullopt, 0, 0.0, DeltaReason::DistanceOutOfRange};

        double delta = std::round((curr_time - *ref_t) * 1000.0) / 1000.0;
        return {true, delta, ref->is_external ? 0 : ref->lap_number, ref->total_time, DeltaReason::None};
    }
};

} // namespace osw
