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

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <linux/input.h>
#include <string>
#include <sys/ioctl.h>

namespace osw_ffb {

struct ManualZeroState {
    float software_offset = 0.0f;
    int factory_min = -32767;
    int factory_max = 32767;
    bool factory_captured = false;

    float apply(float raw_norm) const {
        return std::clamp(raw_norm - software_offset, -1.0f, 1.0f);
    }

    void ensure_factory_bounds(int wheel_fd) {
        if (factory_captured || wheel_fd < 0) return;
        struct input_absinfo abs{};
        if (ioctl(wheel_fd, EVIOCGABS(ABS_X), &abs) == 0 && abs.maximum > abs.minimum) {
            factory_min = abs.minimum;
            factory_max = abs.maximum;
            factory_captured = true;
        }
    }

    void save_to_disk(int center_val) const {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::path(std::getenv("HOME") ? std::getenv("HOME") : ".") / ".config/opensimwheel-ffb";
        std::filesystem::create_directories(dir, ec);
        std::ofstream out(dir / "zero_cal.ini");
        if (out.is_open()) out << "center_val=" << center_val << "\n";
    }

    void load_from_disk(int wheel_fd) {
        if (wheel_fd < 0) return;
        ensure_factory_bounds(wheel_fd);
        std::filesystem::path p = std::filesystem::path(std::getenv("HOME") ? std::getenv("HOME") : ".") / ".config/opensimwheel-ffb/zero_cal.ini";
        std::ifstream in(p);
        std::string line;
        while (std::getline(in, line)) {
            if (line.rfind("center_val=", 0) == 0) {
                int cval = std::atoi(line.substr(11).c_str());
                apply_center_value(wheel_fd, cval);
            }
        }
    }

    bool apply_center_value(int wheel_fd, int cur_val) {
        if (wheel_fd < 0) return false;
        ensure_factory_bounds(wheel_fd);
        int span = factory_max - factory_min;
        int factory_mid = (factory_min + factory_max) / 2;
        int max_shift = span / 4; // Sicurezza: max +-25% della corsa totale per evitare asimmetrie estreme
        if (std::abs(cur_val - factory_mid) > max_shift) return false;

        struct input_absinfo abs{};
        if (ioctl(wheel_fd, EVIOCGABS(ABS_X), &abs) == 0) {
            int half_span = span / 2;
            abs.minimum = cur_val - half_span;
            abs.maximum = cur_val + half_span;
            if (ioctl(wheel_fd, EVIOCSABS(ABS_X), &abs) == 0) {
                software_offset = 0.0f;
                return true;
            }
        }
        return false;
    }

    void capture_current(int wheel_fd, float current_raw_norm, std::string& status_out) {
        if (wheel_fd < 0) return;
        struct input_absinfo abs{};
        if (ioctl(wheel_fd, EVIOCGABS(ABS_X), &abs) == 0) {
            if (apply_center_value(wheel_fd, abs.value)) {
                save_to_disk(abs.value);
                status_out = "Zero volante calibrato e salvato a 0.0 gradi!";
                return;
            }
        }
        if (std::fabs(current_raw_norm) <= 0.25f) {
            software_offset = current_raw_norm;
            status_out = "Zero software calibrato a 0.0 gradi!";
        } else {
            status_out = "SICUREZZA: Riporta il volante vicino al centro prima di calibrare lo zero.";
        }
    }

    void reset_factory(int wheel_fd, std::string& status_out) {
        software_offset = 0.0f;
        if (wheel_fd >= 0) {
            ensure_factory_bounds(wheel_fd);
            struct input_absinfo abs{};
            if (ioctl(wheel_fd, EVIOCGABS(ABS_X), &abs) == 0) {
                abs.minimum = factory_min;
                abs.maximum = factory_max;
                (void)ioctl(wheel_fd, EVIOCSABS(ABS_X), &abs);
            }
        }
        std::error_code ec;
        std::filesystem::path p = std::filesystem::path(std::getenv("HOME") ? std::getenv("HOME") : ".") / ".config/opensimwheel-ffb/zero_cal.ini";
        std::filesystem::remove(p, ec);
        status_out = "Zero volante ripristinato ai valori di fabbrica.";
    }
};

} // namespace osw_ffb
