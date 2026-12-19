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

// Copyright (C) 2026 Alex (OpenSimWheel)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "pd_centering.hpp"
#include "manual_zero.hpp"

namespace osw_ffb {

struct InputDeviceInfo {
    std::string event_path;
    std::string name;
    std::string driver;
    std::string vid;
    std::string pid;
    std::string hid_bus_id;
    std::string sysfs_range_path;
    bool has_ff = false;
    bool supports_gain = false;
    bool supports_autocenter = false;
    bool supports_spring = false;
    bool supports_damper = false;
    bool supports_friction = false;
    bool supports_periodic = false;
    bool supports_constant = false;
    int current_range = 900;
};

struct PedalCurve {
    int dz_min_pct = 0;    // 0..25%
    int dz_max_pct = 100;  // 75..100%
    float gamma = 1.0f;    // 0.50..2.50
    bool invert = false;
};

struct LiveInputState {
    float steer_norm = 0.0f;
    float throttle_norm = 0.0f;
    float brake_norm = 0.0f;
    float clutch_norm = 0.0f;
    float throttle_cal = 0.0f;
    float brake_cal = 0.0f;
    float clutch_cal = 0.0f;
    std::array<bool, 128> buttons{};
    int active_button_count = 0;
    int last_button_num = 0;
    int rel_wheel_delta = 0;
};

class FfbEngine {
public:
    FfbEngine();
    ~FfbEngine();

    void scan_devices();
    const std::vector<InputDeviceInfo>& devices() const { return devices_; }
    int selected_wheel_idx() const { return selected_wheel_; }
    void select_wheel(int idx);

    void poll_inputs();
    const LiveInputState& state() const { return state_; }

    bool set_gain(int gain_pct);
    bool set_autocenter(int auto_pct);
    bool set_rotation_range(int degrees);
    bool update_passive_effects(int damper_pct, int friction_pct, int spring_pct);

    bool run_test_effect(int test_type);
    void set_manual_zero(bool reset_default = false);
    void stop_all_effects();

    bool save_profile(const std::string& profile_name, int gain, int autocenter, int range, int damper, int friction, int spring);
    bool load_profile(const std::string& profile_name, int& gain, int& autocenter, int& range, int& damper, int& friction, int& spring);
    std::vector<std::string> list_profiles() const;
    std::string detect_running_sim() const;
    void set_passive_suspended(bool suspend, int damper_pct, int friction_pct, int spring_pct);
    void create_default_profiles();

    std::array<PedalCurve, 3> pedal_curves{};
    void apply_pedal_calibration();
    bool set_virtual_pedals_enabled(bool enable);
    bool virtual_pedals_enabled() const { return uinput_fd_ >= 0; }

    std::array<std::string, 96> button_labels{};
    void save_button_labels() const;
    void load_button_labels();

    std::string build_diagnostic_report(int gain, int autocenter, int range, int damper, int friction, int spring) const;
    bool is_pidff_module_loaded() const;

    std::string last_status() const { return last_status_; }

private:
    void close_fds();
    void open_all_devices();
    void erase_effect(int& effect_id);
    void emit_virtual_pedals();

    std::vector<InputDeviceInfo> devices_;
    std::vector<int> fds_;
    int selected_wheel_ = -1;
    int selected_wheel_fd_ = -1;
    int uinput_fd_ = -1;
    LiveInputState state_{};

    int eff_damper_id_ = -1;
    int eff_friction_id_ = -1;
    int eff_spring_id_ = -1;
    int eff_test_id_ = -1;
    float centering_prev_err_ = 0.0f;
    bool centering_active_ = false;
    PdCenteringState pd_center_{};
    ManualZeroState manual_zero_{};
    bool passive_suspended_ = false;
    int centering_ticks_ = 0;

    std::string last_status_ = "Pronto";
};

} // namespace osw_ffb
