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

#include "core/lap_and_profile.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

namespace telemetry::core {

void LapTelemetryTracker::reset() {
    lap_start_sec_ = -1.0;
    current_lap_sec_ = 0.0;
    best_lap_sec_ = 0.0;
    last_lap_sec_ = 0.0;
    live_delta_sec_ = 0.0;
    prev_dist_m_ = -1.0f;
    current_lap_max_speed_ = 0.0f;
    current_trace_.clear();
    best_trace_.clear();
    laps_.clear();
}

void LapTelemetryTracker::update(const TelemetryFrame& frame, double monotonic_sec) {
    if (frame.speed_kmh < 2.0f && frame.rpm < 500.0f) {
        return;
    }

    if (lap_start_sec_ < 0.0) {
        lap_start_sec_ = monotonic_sec;
        prev_dist_m_ = frame.lap_distance_m;
    }

    current_lap_sec_ = std::max(0.0, monotonic_sec - lap_start_sec_);
    current_lap_max_speed_ = std::max(current_lap_max_speed_, frame.speed_kmh);

    // Rileva passaggio sul traguardo (lap_distance_m torna vicino a 0 dopo > 400m percorsi)
    const bool crossed_line = (prev_dist_m_ > 400.0f && frame.lap_distance_m >= 0.0f && frame.lap_distance_m < 120.0f);

    if (crossed_line && current_lap_sec_ >= 15.0) {
        last_lap_sec_ = current_lap_sec_;
        const bool new_best = (best_lap_sec_ <= 0.0 || last_lap_sec_ < best_lap_sec_);
        if (new_best) {
            best_lap_sec_ = last_lap_sec_;
            best_trace_ = current_trace_;
        }

        LapRecord rec{};
        rec.lap_number = static_cast<int>(laps_.size()) + 1;
        rec.lap_time_sec = last_lap_sec_;
        rec.delta_to_best_sec = (best_lap_sec_ > 0.0) ? (last_lap_sec_ - best_lap_sec_) : 0.0;
        rec.max_speed_kmh = current_lap_max_speed_;
        rec.is_best = new_best;
        laps_.push_back(rec);

        lap_start_sec_ = monotonic_sec;
        current_lap_sec_ = 0.0;
        current_lap_max_speed_ = 0.0f;
        current_trace_.clear();
        live_delta_sec_ = 0.0;
    } else if (frame.lap_distance_m > 0.0f) {
        if (current_trace_.empty() || (frame.lap_distance_m - current_trace_.back().dist_m) >= 15.0f) {
            current_trace_.push_back(DistPoint{frame.lap_distance_m, current_lap_sec_});
        }

        if (!best_trace_.empty()) {
            auto it = std::lower_bound(
                best_trace_.begin(), best_trace_.end(), frame.lap_distance_m,
                [](const DistPoint& pt, float d) { return pt.dist_m < d; });
            if (it != best_trace_.end()) {
                live_delta_sec_ = current_lap_sec_ - it->elapsed_sec;
            }
        }
    }

    prev_dist_m_ = frame.lap_distance_m;
}

bool LapTelemetryTracker::export_csv(const std::string& filepath) const {
    std::ofstream out(filepath, std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }
    out << "Lap,LapTimeSec,DeltaToBestSec,MaxSpeedKmh,BestLap\n";
    for (const auto& r : laps_) {
        char line[128]{};
        std::snprintf(line, sizeof(line), "%d,%.3f,%+.3f,%.1f,%s\n",
                      r.lap_number, r.lap_time_sec, r.delta_to_best_sec, r.max_speed_kmh,
                      r.is_best ? "YES" : "NO");
        out << line;
    }
    return true;
}

AutoSimProfile AutoProfileManager::resolve_for_source(std::string_view sim_name, float max_rpm) noexcept {
    if (sim_name.find("F1") != std::string_view::npos || max_rpm >= 11500.0f) {
        return AutoSimProfile{"Formula / Open-Wheel (360 deg)", 360, 96};
    }
    if (sim_name.find("Rally") != std::string_view::npos || sim_name.find("WRC") != std::string_view::npos) {
        return AutoSimProfile{"Rally / WRC (540 deg)", 540, 92};
    }
    if (sim_name.find("ETS2") != std::string_view::npos || sim_name.find("ATS") != std::string_view::npos ||
        sim_name.find("BeamNG") != std::string_view::npos) {
        return AutoSimProfile{"Street / Truck / Drift (900 deg)", 900, 90};
    }
    return AutoSimProfile{"GT3 / Endurance / Prototype (540 deg)", 540, 94};
}

bool AutoProfileManager::apply_pxn_hardware_angle(uint16_t degrees, uint8_t force_pct) {
#ifdef _WIN32
    (void)degrees;
    (void)force_pct;
    return false;
#else
    const uint16_t deg = std::clamp<uint16_t>(degrees, 180, 1440);
    const uint8_t fp = std::clamp<uint8_t>(force_pct, 10, 100);
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/sys/class/hidraw", ec)) {
        const std::string name = entry.path().filename().string();
        const auto uevent_path = entry.path() / "device" / "uevent";
        const auto desc_path = entry.path() / "device" / "report_descriptor";
        if (!std::filesystem::exists(uevent_path, ec) || !std::filesystem::exists(desc_path, ec)) continue;

        std::ifstream uf(uevent_path);
        std::string content((std::istreambuf_iterator<char>(uf)), std::istreambuf_iterator<char>());
        if (content.find("36E6") == std::string::npos && content.find("36e6") == std::string::npos) continue;
        if (content.find("4003") == std::string::npos) continue;
        if (std::filesystem::file_size(desc_path, ec) != 29) continue;

        const std::string dev_path = "/dev/" + name;
        const int fd = ::open(dev_path.c_str(), O_RDWR | O_NONBLOCK);
        if (fd < 0) continue;

        uint8_t pkt[63]{};
        pkt[0] = 0x01;
        pkt[1] = 0x41;
        pkt[2] = 0xE0;
        pkt[3] = 0x09;
        pkt[4] = static_cast<uint8_t>(deg & 0xFFu);
        pkt[5] = static_cast<uint8_t>((deg >> 8) & 0xFFu);
        pkt[6] = fp;
        pkt[7] = 0x64; pkt[8] = 0x64; pkt[9] = 0x64; pkt[10] = 0x64; pkt[11] = 0x64;
        const ssize_t wr = ::write(fd, pkt, sizeof(pkt));
        ::close(fd);
        if (wr > 0) return true;
    }
    return false;
#endif
}

} // namespace telemetry::core
