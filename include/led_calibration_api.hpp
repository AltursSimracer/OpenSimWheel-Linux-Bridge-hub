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

#pragma once
#include "pmr_rpm_profiles.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

struct LedCalibrationState {
    bool override_enabled = false;
    int start_pct = 40;           // 10..85 (%)
    int shift_pct = 91;           // 50..100 (%)
    std::size_t tail_offset = 44; // 44 -> (n-44), 40 -> (n-40)
};

class LedCalibrationApiController {
public:
    explicit LedCalibrationApiController(
        PmrTelemetryMapper& mapper,
        std::filesystem::path storage_path = "config/led_calibration.json"
    ) : mapper_(mapper), storage_path_(std::move(storage_path)) {
        loadFromDisk();
    }

    // GET /api/telemetry/led-calibration
    std::string handleGet() const {
        std::lock_guard<std::mutex> lock(mtx_);
        return serializeState(false);
    }

    // POST /api/telemetry/led-calibration
    std::string handlePost(std::string_view json_body) {
        std::lock_guard<std::mutex> lock(mtx_);
        applyJsonLocked(json_body);
        syncMapperLocked();
        saveToDiskLocked();
        return serializeState(true);
    }

private:
    void applyJsonLocked(std::string_view json_body) {
        if (auto b = parseBool(json_body, "override_enabled"); b.has_value()) {
            state_.override_enabled = *b;
        }
        if (auto v = parseInt(json_body, "start_pct"); v.has_value()) {
            state_.start_pct = std::clamp(*v, 10, 85);
        }
        if (auto v = parseInt(json_body, "shift_pct"); v.has_value()) {
            state_.shift_pct = std::clamp(*v, 50, 100);
        }
        if (state_.shift_pct <= state_.start_pct) {
            state_.shift_pct = std::min(100, state_.start_pct + 5);
        }
        if (auto v = parseInt(json_body, "tail_offset"); v.has_value() && (*v == 40 || *v == 44)) {
            state_.tail_offset = static_cast<std::size_t>(*v);
        }
    }

    void syncMapperLocked() {
        mapper_.setRuntimeOverride(
            state_.override_enabled,
            static_cast<float>(state_.start_pct) / 100.0f,
            static_cast<float>(state_.shift_pct) / 100.0f,
            state_.tail_offset
        );
    }

    std::string serializeState(bool include_status) const {
        char buf[224];
        if (include_status) {
            std::snprintf(
                buf, sizeof(buf),
                R"({"status":"ok","override_enabled":%s,"start_pct":%d,"shift_pct":%d,"tail_offset":%zu})",
                state_.override_enabled ? "true" : "false",
                state_.start_pct,
                state_.shift_pct,
                state_.tail_offset
            );
        } else {
            std::snprintf(
                buf, sizeof(buf),
                R"({"override_enabled":%s,"start_pct":%d,"shift_pct":%d,"tail_offset":%zu})",
                state_.override_enabled ? "true" : "false",
                state_.start_pct,
                state_.shift_pct,
                state_.tail_offset
            );
        }
        return std::string(buf);
    }

    void loadFromDisk() {
        std::lock_guard<std::mutex> lock(mtx_);
        std::error_code ec;
        if (!std::filesystem::exists(storage_path_, ec)) {
            syncMapperLocked();
            return;
        }

        std::ifstream ifs(storage_path_);
        if (!ifs.is_open()) {
            syncMapperLocked();
            return;
        }

        std::ostringstream oss;
        oss << ifs.rdbuf();
        applyJsonLocked(oss.str());
        syncMapperLocked();
    }

    bool saveToDiskLocked() const {
        std::error_code ec;
        if (storage_path_.has_parent_path()) {
            std::filesystem::create_directories(storage_path_.parent_path(), ec);
        }

        std::filesystem::path tmp_path = storage_path_;
        tmp_path += ".tmp";

        {
            std::ofstream ofs(tmp_path, std::ios::trunc);
            if (!ofs.is_open()) {
                return false;
            }
            ofs << serializeState(false) << '\n';
            ofs.flush();
            if (!ofs.good()) {
                return false;
            }
        }

        std::filesystem::rename(tmp_path, storage_path_, ec);
        if (ec) {
            std::filesystem::remove(tmp_path, ec);
            return false;
        }
        return true;
    }

    static std::optional<int> parseInt(std::string_view json, std::string_view key) {
        const auto pos = json.find(key);
        if (pos == std::string_view::npos) return std::nullopt;
        const auto colon = json.find(':', pos + key.size());
        if (colon == std::string_view::npos) return std::nullopt;
        const char* start = json.data() + colon + 1;
        char* end = nullptr;
        long val = std::strtol(start, &end, 10);
        if (end == start) return std::nullopt;
        return static_cast<int>(val);
    }

    static std::optional<bool> parseBool(std::string_view json, std::string_view key) {
        const auto pos = json.find(key);
        if (pos == std::string_view::npos) return std::nullopt;
        const auto colon = json.find(':', pos + key.size());
        if (colon == std::string_view::npos) return std::nullopt;
        const auto sub = json.substr(colon + 1, 10);
        if (sub.find("true") != std::string_view::npos) return true;
        if (sub.find("false") != std::string_view::npos) return false;
        return std::nullopt;
    }

    PmrTelemetryMapper& mapper_;
    std::filesystem::path storage_path_;
    mutable std::mutex mtx_;
    LedCalibrationState state_{};
};
