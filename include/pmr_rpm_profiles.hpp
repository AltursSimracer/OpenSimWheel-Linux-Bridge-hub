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
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

enum class PmrCarClass {
    Default,
    GT3,
    Prototype,
    Road
};

struct PmrRpmProfile {
    std::size_t max_rpm_tail_offset = 44; // 44 -> (n - 44), 40 -> (n - 40)
    float start_ratio = 0.40f;            // Accensione 1° LED (40% max_rpm)
    float shift_ratio = 0.91f;            // Accensione 15° LED / lampeggio (91% max_rpm)
    float deadband_rpm = 5.0f;            // Filtro anti-sfarfallio
};

class PmrTelemetryMapper {
public:
    PmrTelemetryMapper() {
        profiles_[PmrCarClass::Default]   = {44, 0.40f, 0.91f, 5.0f};
        profiles_[PmrCarClass::GT3]       = {44, 0.40f, 0.91f, 5.0f};
        profiles_[PmrCarClass::Prototype] = {40, 0.42f, 0.92f, 5.0f};
        profiles_[PmrCarClass::Road]      = {44, 0.35f, 0.90f, 5.0f};
    }

    void setProfile(PmrCarClass car_class, const PmrRpmProfile& profile) {
        profiles_[car_class] = profile;
    }

    void setRuntimeOverride(bool enabled, float start_ratio, float shift_ratio, std::size_t tail_offset = 0) {
        override_enabled_ = enabled;
        runtime_override_.start_ratio = std::clamp(start_ratio, 0.10f, 0.85f);
        runtime_override_.shift_ratio = std::clamp(shift_ratio, 0.50f, 1.00f);
        if (tail_offset == 40 || tail_offset == 44) {
            runtime_override_.max_rpm_tail_offset = tail_offset;
        }
    }

    const PmrRpmProfile& getEffectiveProfile(PmrCarClass car_class) const {
        if (override_enabled_) {
            return runtime_override_;
        }
        auto it = profiles_.find(car_class);
        return (it != profiles_.end()) ? it->second : profiles_.at(PmrCarClass::Default);
    }

    static PmrCarClass classifyFromName(std::string_view class_name) {
        if (class_name.find("GT3") != std::string_view::npos ||
            class_name.find("GTE") != std::string_view::npos ||
            class_name.find("GT4") != std::string_view::npos) {
            return PmrCarClass::GT3;
        }
        if (class_name.find("LMP") != std::string_view::npos ||
            class_name.find("Hypercar") != std::string_view::npos ||
            class_name.find("Proto") != std::string_view::npos ||
            class_name.find("DPI") != std::string_view::npos) {
            return PmrCarClass::Prototype;
        }
        if (class_name.find("Road") != std::string_view::npos ||
            class_name.find("Street") != std::string_view::npos ||
            class_name.find("Trackday") != std::string_view::npos) {
            return PmrCarClass::Road;
        }
        return PmrCarClass::Default;
    }

private:
    std::unordered_map<PmrCarClass, PmrRpmProfile> profiles_;
    bool override_enabled_ = false;
    PmrRpmProfile runtime_override_{44, 0.40f, 0.91f, 5.0f};
};
