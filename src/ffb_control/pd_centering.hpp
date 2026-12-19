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
#include <cstdint>
#include <linux/input.h>
#include <string>
#include <sys/ioctl.h>
#include <unistd.h>

namespace osw_ffb {

struct PdCenteringState {
    bool active = false;
    int ticks = 0;
    float cal_p0 = 0.0f;
    float prev_err = 0.0f;
    float vel_filtered = 0.0f;
    float integral_err = 0.0f;
    int dir_for_positive_err = 0;
    int last_applied_dir = -1;
    int oppose_ticks = 0;

    void reset(float initial_err) {
        active = true;
        ticks = 0;
        cal_p0 = initial_err;
        prev_err = initial_err;
        vel_filtered = 0.0f;
        integral_err = 0.0f;
        dir_for_positive_err = 0;
        last_applied_dir = -1;
        oppose_ticks = 0;
    }
};

inline void step_pd_centering(int fd, PdCenteringState& st, float err, int& eff_id, std::string& status_out) {
    if (!st.active || fd < 0) return;

    auto stop_eff = [&]() {
        if (eff_id >= 0) {
            ioctl(fd, EVIOCRMFF, eff_id);
            eff_id = -1;
        }
    };

    st.ticks++;
    if (st.ticks == 1) {
        st.reset(err);
        st.ticks = 1;
    }

    // Fase 1: sonda progressiva ultra-dolce per rilevare il verso reale senza scatti
    if (st.dir_for_positive_err == 0) {
        float delta = err - st.cal_p0;
        if (std::fabs(delta) >= 0.0035f) {
            st.dir_for_positive_err = (delta > 0.0f) ? 1 : -1;
            stop_eff();
            st.last_applied_dir = -1;
            st.prev_err = err;
            st.vel_filtered = 0.0f;
            st.integral_err = 0.0f;
            st.ticks = 20;
        } else if (st.ticks >= 55) {
            st.active = false;
            stop_eff();
            status_out = "SICUREZZA: Centraggio annullato (volante trattenuto).";
        } else if (st.ticks % 2 == 0) {
            struct ff_effect probe{};
            probe.type = FF_CONSTANT;
            probe.id = static_cast<int16_t>(eff_id);
            probe.direction = 0x4000;
            probe.replay.length = 220;
            probe.u.constant.level = static_cast<int16_t>(std::clamp(180 + st.ticks * 45, 180, 2300));
            if (ioctl(fd, EVIOCSFF, &probe) == 0) {
                eff_id = probe.id;
                struct input_event play{ {}, EV_FF, static_cast<uint16_t>(eff_id), 1 };
                (void)write(fd, &play, sizeof(play));
            }
        }
        return;
    }

    // Fase 2: controllore PID morbido con velocità filtrata e integratore anti-cogging finale
    float raw_vel = err - st.prev_err;
    st.prev_err = err;
    st.vel_filtered = st.vel_filtered * 0.65f + raw_vel * 0.35f;

    // Sicurezza intervento manuale: se l'utente spinge contro il ritorno, disattiva subito
    if ((err > 0.025f && st.vel_filtered > 0.0035f) || (err < -0.025f && st.vel_filtered < -0.0035f)) {
        st.oppose_ticks++;
        if (st.oppose_ticks >= 5) {
            st.active = false;
            stop_eff();
            status_out = "SICUREZZA: Centraggio interrotto (intervento manuale rilevato).";
            return;
        }
    } else {
        st.oppose_ticks = 0;
    }

    // Arrivo preciso dentro +-0.4 deg a volante fermo
    if (std::fabs(err) <= 0.0010f && std::fabs(st.vel_filtered) <= 0.0006f) {
        st.active = false;
        stop_eff();
        status_out = "Volante centrato a 0.0 deg!";
        return;
    }

    if (st.ticks > 420) {
        st.active = false;
        stop_eff();
        status_out = "Centraggio completato (timeout sicurezza).";
        return;
    }

    if (st.ticks % 2 == 0) {
        // Integratore leggero solo vicino al centro (ultimi ~12 gradi) per vincere i poli magnetici
        if (std::fabs(err) < 0.028f) {
            st.integral_err = std::clamp(st.integral_err + err * 0.04f, -0.018f, 0.018f);
        } else {
            st.integral_err = 0.0f;
        }

        float kd = (std::fabs(err) < 0.06f) ? 26.0f : 15.0f;
        float pid_out = (err * 1.15f) + st.integral_err + (st.vel_filtered * kd);

        bool want_dir_0xC000 = (pid_out > 0.0f) ? (st.dir_for_positive_err == 1) : (st.dir_for_positive_err == -1);
        uint16_t target_dir = want_dir_0xC000 ? 0xC000 : 0x4000;
        if (static_cast<int>(target_dir) != st.last_applied_dir) {
            stop_eff();
            st.last_applied_dir = static_cast<int>(target_dir);
        }

        struct ff_effect eff{};
        eff.type = FF_CONSTANT;
        eff.id = static_cast<int16_t>(eff_id);
        eff.direction = target_dir;
        eff.replay.length = 250;

        float t = std::clamp(static_cast<float>(st.ticks - 20) / 60.0f, 0.0f, 1.0f);
        float smooth_ramp = t * t * (3.0f - 2.0f * t);
        float base_floor = (std::fabs(err) > 0.0012f) ? 620.0f : 0.0f;
        float raw_mag = std::fabs(pid_out) * 4100.0f + base_floor;
        float safe_mag = std::clamp(raw_mag * smooth_ramp, 0.0f, 3800.0f);

        eff.u.constant.level = static_cast<int16_t>(safe_mag);
        if (ioctl(fd, EVIOCSFF, &eff) == 0) {
            eff_id = eff.id;
            struct input_event play{ {}, EV_FF, static_cast<uint16_t>(eff_id), 1 };
            (void)write(fd, &play, sizeof(play));
        }
    }
}

} // namespace osw_ffb
