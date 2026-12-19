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
#include "ffb_engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <linux/input.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace osw_ffb {

namespace {
bool test_bit(int bit, const unsigned long* array) {
    return (array[bit / (8 * sizeof(unsigned long))] >> (bit % (8 * sizeof(unsigned long)))) & 1UL;
}

std::string trim_str(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string to_upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

std::string find_sysfs_range(const fs::path& event_sysfs) {
    std::error_code ec;
    fs::path real_dev = fs::canonical(event_sysfs / "device", ec);
    if (ec) return "";
    fs::path parent = real_dev.parent_path();
    for (int depth = 0; depth < 3 && !parent.empty(); ++depth) {
        for (const char* cand : { "range", "ffb_range", "wheel_range" }) {
            fs::path p = parent / cand;
            if (fs::exists(p, ec)) return p.string();
        }
        parent = parent.parent_path();
    }
    return "";
}
} // namespace

FfbEngine::FfbEngine() { load_button_labels(); scan_devices(); }
FfbEngine::~FfbEngine() {
    set_virtual_pedals_enabled(false); stop_all_effects(); close_fds(); }

void FfbEngine::close_fds() {
    for (int fd : fds_) if (fd >= 0) close(fd);
    fds_.clear();
}

void FfbEngine::scan_devices() {
    stop_all_effects();
    close_fds();
    devices_.clear();
    selected_wheel_ = -1; selected_wheel_fd_ = -1;

    std::vector<fs::path> ev_paths;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator("/dev/input", ec)) {
        std::string fn = entry.path().filename().string();
        if (fn.rfind("event", 0) == 0) ev_paths.push_back(entry.path());
    }
    std::sort(ev_paths.begin(), ev_paths.end(), [](const fs::path& a, const fs::path& b) {
        return std::atoi(a.filename().string().c_str() + 5) < std::atoi(b.filename().string().c_str() + 5);
    });

    for (const auto& evp : ev_paths) {
        fs::path sys_ev_pre = fs::path("/sys/class/input") / evp.filename();
        std::string ff_cap = "0", abs_cap = "0", rel_cap = "0", key_cap = "0", pre_name = "", uev_line = "";
        { std::ifstream fk(sys_ev_pre / "device/capabilities/key"); std::getline(fk, key_cap); }
        { std::ifstream f1(sys_ev_pre / "device/capabilities/ff"); std::getline(f1, ff_cap); }
        { std::ifstream f2(sys_ev_pre / "device/capabilities/abs"); std::getline(f2, abs_cap); }
        { std::ifstream f2b(sys_ev_pre / "device/capabilities/rel"); std::getline(f2b, rel_cap); }
        { std::ifstream f3(sys_ev_pre / "device/name"); std::getline(f3, pre_name); }
        { std::ifstream f4(sys_ev_pre / "device/uevent"); std::string l; while (std::getline(f4, l)) uev_line += l + " "; }
        std::string upre = to_upper(pre_name);
        if (upre.find("KEYBOARD") != std::string::npos || upre.find("MOUSE") != std::string::npos || upre.find("CONSUMER CONTROL") != std::string::npos || upre.find("SYSTEM CONTROL") != std::string::npos) {
            continue;
        }
        std::string uuev = to_upper(uev_line);
        bool maybe_sim = (trim_str(ff_cap) != "0" && !ff_cap.empty()) ||
                         (trim_str(abs_cap) != "0" && !abs_cap.empty()) ||
                         (trim_str(rel_cap) != "0" && !rel_cap.empty()) ||
                         (trim_str(key_cap) != "0" && !key_cap.empty()) ||
                         uuev.find("36E6") != std::string::npos ||
                         uuev.find("044F") != std::string::npos ||
                         uuev.find("346E") != std::string::npos ||
                         upre.find("PXN") != std::string::npos ||
                         upre.find("WHEEL") != std::string::npos ||
                         upre.find("PEDAL") != std::string::npos ||
                         upre.find("MOZA") != std::string::npos ||
                         upre.find("SIMAGIC") != std::string::npos ||
                         upre.find("FANATEC") != std::string::npos ||
                         upre.find("LOGITECH") != std::string::npos ||
                         upre.find("THRUSTMASTER") != std::string::npos;
        if (!maybe_sim) continue;

        int fd = open(evp.c_str(), O_RDWR | O_NONBLOCK);
        bool rw = true;
        if (fd < 0) { fd = open(evp.c_str(), O_RDONLY | O_NONBLOCK); rw = false; }
        if (fd < 0) continue;

        char name_buf[256] = "Unknown Device";
        ioctl(fd, EVIOCGNAME(sizeof(name_buf)), name_buf);
        struct input_id id{};
        ioctl(fd, EVIOCGID, &id);

        unsigned long ev_bits[(EV_MAX + 7) / 8]{};
        unsigned long abs_bits[(ABS_MAX + 7) / 8]{};
        unsigned long key_bits[(KEY_MAX + 7) / 8]{};
        unsigned long ff_bits[(FF_MAX + 7) / 8]{};
        ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits);
        if (test_bit(EV_ABS, ev_bits)) ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits);
        if (test_bit(EV_KEY, ev_bits)) ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits);
        if (test_bit(EV_FF, ev_bits))  ioctl(fd, EVIOCGBIT(EV_FF, sizeof(ff_bits)), ff_bits);

        bool has_ff = rw && test_bit(EV_FF, ev_bits);
        bool has_rel = test_bit(EV_REL, ev_bits);
        bool has_axes = has_rel || test_bit(ABS_X, abs_bits) || test_bit(ABS_Y, abs_bits) || test_bit(ABS_Z, abs_bits) || test_bit(ABS_RZ, abs_bits);
        bool has_joy = false;
        for (int b = BTN_JOYSTICK; b < BTN_DIGI; ++b) if (test_bit(b, key_bits)) { has_joy = true; break; }

        std::string uname = to_upper(name_buf);
        bool is_sim_named = (uname.find("PXN") != std::string::npos || uname.find("CB1") != std::string::npos || uname.find("PEDAL") != std::string::npos || uname.find("WHEEL") != std::string::npos);
        if (uname.find("VIRTUAL") != std::string::npos || uname.find("OPENSIMWHEEL") != std::string::npos || uname.find("KEYBOARD") != std::string::npos || uname.find("MOUSE") != std::string::npos || uname.find("CONSUMER CONTROL") != std::string::npos || uname.find("SYSTEM CONTROL") != std::string::npos || (!has_ff && !has_axes && !has_joy && !is_sim_named)) {
            close(fd);
            continue;
        }

        std::string clean_name = trim_str(name_buf);
        char hex_v[8], hex_p[8];
        std::snprintf(hex_v, sizeof(hex_v), "%04X", id.vendor);
        std::snprintf(hex_p, sizeof(hex_p), "%04X", id.product);
        int existing_idx = -1;
        for (size_t di = 0; di < devices_.size(); ++di) {
            if (devices_[di].name == clean_name && devices_[di].vid == std::string(hex_v) && devices_[di].pid == std::string(hex_p)) {
                existing_idx = static_cast<int>(di);
                break;
            }
        }
        if (existing_idx >= 0 && (!has_ff || devices_[existing_idx].has_ff)) {
            fds_.push_back(fd);
            continue;
        }

        InputDeviceInfo info;
        info.event_path = evp.string();
        info.name = clean_name;
        info.vid = hex_v;
        info.pid = hex_p;

        fs::path sys_ev = fs::path("/sys/class/input") / evp.filename();
        info.sysfs_range_path = find_sysfs_range(sys_ev);
        if (!info.sysfs_range_path.empty()) {
            std::ifstream rf(info.sysfs_range_path);
            int rval = 900;
            if (rf >> rval && rval >= 90 && rval <= 2520) info.current_range = rval;
        }

        fs::path real_dev = fs::canonical(sys_ev / "device", ec);
        info.driver = "evdev";
        if (!ec) {
            fs::path cur = real_dev;
            for (int depth = 0; depth < 3 && !cur.empty(); ++depth) {
                std::error_code ec2;
                fs::path drv_link = fs::canonical(cur / "driver", ec2);
                if (!ec2) {
                    info.hid_bus_id = cur.filename().string();
                    info.driver = drv_link.filename().string();
                    break;
                }
                cur = cur.parent_path();
            }
        }

        info.has_ff = has_ff;
        if (has_ff) {
            info.supports_gain       = test_bit(FF_GAIN, ff_bits);
            info.supports_autocenter = test_bit(FF_AUTOCENTER, ff_bits);
            info.supports_spring     = test_bit(FF_SPRING, ff_bits);
            info.supports_damper     = test_bit(FF_DAMPER, ff_bits);
            info.supports_friction   = test_bit(FF_FRICTION, ff_bits);
            info.supports_periodic   = test_bit(FF_PERIODIC, ff_bits);
            info.supports_constant   = test_bit(FF_CONSTANT, ff_bits);
        }

        if (existing_idx >= 0) {
            devices_[existing_idx] = info;
            fds_.push_back(fd);
            if (has_ff) { selected_wheel_ = existing_idx; selected_wheel_fd_ = fd; }
        } else {
            devices_.push_back(info);
            fds_.push_back(fd);
            if (has_ff && selected_wheel_ < 0) { selected_wheel_ = static_cast<int>(devices_.size()) - 1; selected_wheel_fd_ = fd; manual_zero_.load_from_disk(fd); }
        }
    }

    if (selected_wheel_ < 0 && !devices_.empty()) { selected_wheel_ = 0; selected_wheel_fd_ = fds_.empty() ? -1 : fds_[0]; }
    last_status_ = devices_.empty() ? "Nessun volante/pedale rilevato" : ("Rilevati " + std::to_string(devices_.size()) + " dispositivi sim-racing");
}

void FfbEngine::select_wheel(int idx) {
    if (idx >= 0 && idx < static_cast<int>(devices_.size())) {
        stop_all_effects();
        selected_wheel_ = idx;
        selected_wheel_fd_ = -1;
        for (int fd : fds_) {
            char nb[256]{};
            ioctl(fd, EVIOCGNAME(sizeof(nb)), nb);
            if (trim_str(nb) == devices_[idx].name) { selected_wheel_fd_ = fd; break; }
        }
    }
}

void FfbEngine::poll_inputs() {
    for (size_t i = 0; i < fds_.size(); ++i) {
        int fd = fds_[i];
        if (fd < 0) continue;
        struct input_event ev{};
        while (read(fd, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
            if (ev.type == EV_ABS) {
                struct input_absinfo abs{};
                if (ev.code == ABS_HAT0X) {
                    state_.buttons[92] = (ev.value < 0); // HAT Left -> BTN #93
                    state_.buttons[93] = (ev.value > 0); // HAT Right -> BTN #94
                    if (ev.value != 0) state_.last_button_num = (ev.value < 0) ? 93 : 94;
                } else if (ev.code == ABS_HAT0Y) {
                    state_.buttons[94] = (ev.value < 0); // HAT Up -> BTN #95
                    state_.buttons[95] = (ev.value > 0); // HAT Down -> BTN #96
                    if (ev.value != 0) state_.last_button_num = (ev.value < 0) ? 95 : 96;
                } else if (ioctl(fd, EVIOCGABS(ev.code), &abs) == 0 && abs.maximum > abs.minimum) {
                    float n = std::clamp(static_cast<float>(ev.value - abs.minimum) / static_cast<float>(abs.maximum - abs.minimum), 0.0f, 1.0f);
                    if (fd == selected_wheel_fd_) {
                        if (ev.code == ABS_X) state_.steer_norm = manual_zero_.apply(n * 2.0f - 1.0f);
                        else if (ev.code == ABS_GAS || ev.code == ABS_Y) state_.throttle_norm = n;
                        else if (ev.code == ABS_BRAKE || ev.code == ABS_RZ) state_.brake_norm = n;
                    } else {
                        // Pedaliere USB dedicate (es. Thrustmaster T-LCM: ABS_X=Gas, ABS_Z=Freno, ABS_Y=Frizione)
                        if (ev.code == ABS_X || ev.code == ABS_GAS) state_.throttle_norm = n;
                        else if (ev.code == ABS_Z || ev.code == ABS_RZ || ev.code == ABS_BRAKE) state_.brake_norm = n;
                        else if (ev.code == ABS_Y) state_.clutch_norm = n;
                    }
                }
            } else if (ev.type == EV_REL) {
                if (ev.value != 0) state_.rel_wheel_delta = ev.value;
            } else if (ev.type == EV_KEY) {
                int idx = -1;
                if (ev.code >= BTN_MISC && ev.code < BTN_JOYSTICK) idx = ev.code - BTN_MISC;               // 256..287 -> 0..31 (PXN-CB1 tasti/rotori)
                else if (ev.code >= BTN_JOYSTICK && ev.code < BTN_DIGI) idx = 32 + (ev.code - BTN_JOYSTICK); // 288..319 -> 32..63
                else if (ev.code >= BTN_TRIGGER_HAPPY && ev.code < BTN_TRIGGER_HAPPY + 32) idx = 64 + (ev.code - BTN_TRIGGER_HAPPY); // 704..735 -> 64..95 (VD10 manettini)
                else if (ev.code >= 1 && ev.code <= 92) idx = ev.code - 1;                                   // Tasti HID standard (ESC=1, ENTER=28, ecc.)
                if (idx >= 0 && idx < 128) {
                    state_.buttons[idx] = (ev.value != 0);
                    if (ev.value != 0) state_.last_button_num = idx + 1;
                }
            }
        }
    }
    int cnt = 0;
    for (bool b : state_.buttons) if (b) cnt++;
    state_.active_button_count = cnt;
    apply_pedal_calibration();

    if (centering_active_ && selected_wheel_fd_ >= 0) {
        pd_center_.active = true;
        step_pd_centering(selected_wheel_fd_, pd_center_, state_.steer_norm, eff_test_id_, last_status_);
        centering_active_ = pd_center_.active;
    }
}

bool FfbEngine::set_gain(int gain_pct) {
    if (selected_wheel_fd_ < 0) return false;
    struct input_event ie{ {}, EV_FF, FF_GAIN, static_cast<int32_t>(std::clamp(gain_pct, 0, 100) * 0xFFFF / 100) };
    if (write(selected_wheel_fd_, &ie, sizeof(ie)) < 0) { last_status_ = "Errore impostazione FF_GAIN"; return false; }
    last_status_ = "Forza Generale (Gain): " + std::to_string(gain_pct) + "%";
    return true;
}

bool FfbEngine::set_autocenter(int auto_pct) {
    if (selected_wheel_fd_ < 0) return false;
    struct input_event ie{ {}, EV_FF, FF_AUTOCENTER, static_cast<int32_t>(std::clamp(auto_pct, 0, 100) * 0xFFFF / 100) };
    if (write(selected_wheel_fd_, &ie, sizeof(ie)) < 0) { last_status_ = "Autocenter non supportato"; return false; }
    last_status_ = "Autocenter: " + std::to_string(auto_pct) + "%";
    return true;
}

bool FfbEngine::set_rotation_range(int degrees) {
    if (selected_wheel_ < 0 || selected_wheel_ >= static_cast<int>(devices_.size())) return false;
    degrees = std::clamp(degrees, 180, 1440);
    auto& dev = devices_[selected_wheel_];
    if (!dev.sysfs_range_path.empty()) {
        std::ofstream rf(dev.sysfs_range_path);
        if (rf.is_open() && (rf << degrees << "\n").good()) {
            dev.current_range = degrees;
            last_status_ = "Angolo rotazione: " + std::to_string(degrees) + "°";
            return true;
        }
        last_status_ = "Permesso negato su sysfs range (esegui installer.sh)";
        return false;
    }
    dev.current_range = degrees;
    last_status_ = "Scala visiva " + std::to_string(degrees) + "° (per HW range attiva udev hid-universal-pidff)";
    return false;
}

void FfbEngine::erase_effect(int& effect_id) {
    if (effect_id >= 0 && selected_wheel_ >= 0 && selected_wheel_ < static_cast<int>(fds_.size())) {
        ioctl(selected_wheel_fd_, EVIOCRMFF, effect_id);
    }
    effect_id = -1;
}

bool FfbEngine::update_passive_effects(int damper_pct, int friction_pct, int spring_pct) {
    if (selected_wheel_fd_ < 0) return false;
    if (passive_suspended_) { last_status_ = "Simulatore attivo: modifica filtri salvata per il rientro al desktop"; return true; }
    int fd = selected_wheel_fd_;
    const auto& dev = devices_[selected_wheel_];
    if (!dev.has_ff) return false;

    auto upload_cond = [&](uint16_t type, int pct, int& id_slot) {
        if (pct <= 0) { erase_effect(id_slot); return; }
        struct ff_effect eff{};
        eff.type = type;
        eff.id = static_cast<int16_t>(id_slot);
        eff.direction = 0x4000;
        int16_t coeff = static_cast<int16_t>(std::clamp(pct, 0, 100) * 32767 / 100);
        eff.u.condition[0] = { 0x7FFF, 0x7FFF, coeff, coeff, 0, 0 };
        if (ioctl(fd, EVIOCSFF, &eff) == 0) {
            id_slot = eff.id;
            struct input_event play{ {}, EV_FF, static_cast<uint16_t>(id_slot), 1 };
            (void)write(fd, &play, sizeof(play));
        }
    };

    if (dev.supports_damper)   upload_cond(FF_DAMPER, damper_pct, eff_damper_id_);
    if (dev.supports_friction) upload_cond(FF_FRICTION, friction_pct, eff_friction_id_);
    if (dev.supports_spring)   upload_cond(FF_SPRING, spring_pct, eff_spring_id_);
    last_status_ = "Filtri DD aggiornati (D:" + std::to_string(damper_pct) + "% F:" + std::to_string(friction_pct) + "% S:" + std::to_string(spring_pct) + "%)";
    return true;
}

bool FfbEngine::run_test_effect(int test_type) {
    if (selected_wheel_fd_ < 0) return false;
    int fd = selected_wheel_fd_;
    erase_effect(eff_test_id_);
    if (test_type == 0) { last_status_ = "Test FFB fermato"; return true; }

    struct ff_effect eff{};
    eff.id = -1;
    eff.direction = 0x4000;
    eff.replay.length = 2200;

    if (test_type == 1) {
        erase_effect(eff_test_id_);
        centering_active_ = true;
        centering_ticks_ = 0;
        pd_center_.reset(state_.steer_norm);
        last_status_ = "Centraggio dolce verso 0.0 deg...";
        return true;
    } else if (test_type == 2) {
        eff.type = FF_PERIODIC;
        eff.u.periodic.waveform = FF_SINE;
        eff.u.periodic.period = 40;
        eff.u.periodic.magnitude = 11500;
        last_status_ = "Test: Vibrazione cordolo 25Hz (2.2s)";
    } else {
        eff.type = FF_CONSTANT;
        eff.u.constant.level = 10500;
        eff.replay.length = 450;
        last_status_ = "Test: Coppia laterale (0.6s)";
    }

    if (ioctl(fd, EVIOCSFF, &eff) == 0) {
        eff_test_id_ = eff.id;
        struct input_event play{ {}, EV_FF, static_cast<uint16_t>(eff_test_id_), 1 };
        (void)write(fd, &play, sizeof(play));
        return true;
    }
    last_status_ = "Errore invio test FFB";
    return false;
}

void FfbEngine::set_passive_suspended(bool suspend, int damper_pct, int friction_pct, int spring_pct) {
    if (suspend == passive_suspended_) return;
    passive_suspended_ = suspend;
    if (suspend) {
        erase_effect(eff_damper_id_);
        erase_effect(eff_friction_id_);
        erase_effect(eff_spring_id_);
        last_status_ = "Simulatore attivo: filtri desktop sospesi per piena coppia PID";
    } else {
        update_passive_effects(damper_pct, friction_pct, spring_pct);
    }
}

void FfbEngine::set_manual_zero(bool reset_default) {
    stop_all_effects();
    if (reset_default) {
        manual_zero_.reset_factory(selected_wheel_fd_, last_status_);
    } else {
        manual_zero_.capture_current(selected_wheel_fd_, state_.steer_norm, last_status_);
        state_.steer_norm = 0.0f;
    }
}

void FfbEngine::stop_all_effects() {
    centering_active_ = false;
    pd_center_.active = false;
    erase_effect(eff_test_id_);
    erase_effect(eff_damper_id_);
    erase_effect(eff_friction_id_);
    erase_effect(eff_spring_id_);
}

bool FfbEngine::save_profile(const std::string& name, int g, int a, int r, int d, int f, int s) {
    std::error_code ec;
    fs::path dir = fs::path(std::getenv("HOME") ? std::getenv("HOME") : ".") / ".config/opensimwheel-ffb";
    fs::create_directories(dir, ec);
    std::string clean;
    for (char c : name) if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') clean.push_back(c);
    if (clean.empty()) clean = "Default";
    std::ofstream out(dir / (clean + ".ini"));
    if (!out.is_open()) return false;
    out << "gain=" << g << "\nautocenter=" << a << "\nrange=" << r << "\ndamper=" << d << "\nfriction=" << f << "\nspring=" << s << "\n"
        << "p0_min=" << pedal_curves[0].dz_min_pct << "\np0_max=" << pedal_curves[0].dz_max_pct << "\np0_gam=" << pedal_curves[0].gamma << "\n"
        << "p1_min=" << pedal_curves[1].dz_min_pct << "\np1_max=" << pedal_curves[1].dz_max_pct << "\np1_gam=" << pedal_curves[1].gamma << "\n"
        << "p2_min=" << pedal_curves[2].dz_min_pct << "\np2_max=" << pedal_curves[2].dz_max_pct << "\np2_gam=" << pedal_curves[2].gamma << "\n"
        << "p0_inv=" << (pedal_curves[0].invert ? 1 : 0) << "\np1_inv=" << (pedal_curves[1].invert ? 1 : 0) << "\np2_inv=" << (pedal_curves[2].invert ? 1 : 0) << "\n";
    last_status_ = "Profilo salvato: " + clean;
    return true;
}

bool FfbEngine::load_profile(const std::string& name, int& g, int& a, int& r, int& d, int& f, int& s) {
    fs::path p = fs::path(std::getenv("HOME") ? std::getenv("HOME") : ".") / ".config/opensimwheel-ffb" / (name + ".ini");
    std::ifstream in(p);
    if (!in.is_open()) return false;
    std::string line;
    while (std::getline(in, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim_str(line.substr(0, eq));
        int v = std::atoi(trim_str(line.substr(eq + 1)).c_str());
        if (k == "gain") g = v; else if (k == "autocenter") a = v; else if (k == "range") r = v;
        else if (k == "damper") d = v; else if (k == "friction") f = v; else if (k == "spring") s = v;
        else if (k == "p0_min") pedal_curves[0].dz_min_pct = v; else if (k == "p0_max") pedal_curves[0].dz_max_pct = v; else if (k == "p0_gam") pedal_curves[0].gamma = std::atof(trim_str(line.substr(eq + 1)).c_str());
        else if (k == "p1_min") pedal_curves[1].dz_min_pct = v; else if (k == "p1_max") pedal_curves[1].dz_max_pct = v; else if (k == "p1_gam") pedal_curves[1].gamma = std::atof(trim_str(line.substr(eq + 1)).c_str());
        else if (k == "p2_min") pedal_curves[2].dz_min_pct = v; else if (k == "p2_max") pedal_curves[2].dz_max_pct = v; else if (k == "p2_gam") pedal_curves[2].gamma = std::atof(trim_str(line.substr(eq + 1)).c_str());
        else if (k == "p0_inv") pedal_curves[0].invert = (v != 0); else if (k == "p1_inv") pedal_curves[1].invert = (v != 0); else if (k == "p2_inv") pedal_curves[2].invert = (v != 0);
    }
    last_status_ = "Profilo caricato: " + name;
    return true;
}

std::vector<std::string> FfbEngine::list_profiles() const {
    std::vector<std::string> res;
    std::error_code ec;
    fs::path dir = fs::path(std::getenv("HOME") ? std::getenv("HOME") : ".") / ".config/opensimwheel-ffb";
    if (!fs::exists(dir, ec)) return res;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.path().extension() == ".ini") res.push_back(entry.path().stem().string());
    }
    std::sort(res.begin(), res.end());
    return res;
}


std::string FfbEngine::detect_running_sim() const {
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator("/proc", ec)) {
        std::string pid_str = entry.path().filename().string();
        if (pid_str.empty() || !std::isdigit(static_cast<unsigned char>(pid_str[0]))) continue;
        std::ifstream cmdf(entry.path() / "cmdline", std::ios::binary);
        if (!cmdf.is_open()) continue;
        std::string cmd((std::istreambuf_iterator<char>(cmdf)), std::istreambuf_iterator<char>());
        for (char& c : cmd) if (c == '\0') c = ' ';
        std::string ucmd = to_upper(cmd);
        if (ucmd.find("LE MANS ULTIMATE") != std::string::npos) return "LMU";
        if (ucmd.find("AC2-WIN64-SHIPPING") != std::string::npos) return "ACC";
        if (ucmd.find("ASSETTOCORSAEVO") != std::string::npos || ucmd.find("ACS.EXE") != std::string::npos) return "AC";
        if (ucmd.find("RFACTOR2.EXE") != std::string::npos) return "RF2";
        if (ucmd.find("AMS2AVX.EXE") != std::string::npos || ucmd.find("AMS2.EXE") != std::string::npos) return "AMS2";
        if (ucmd.find("RRRE64.EXE") != std::string::npos || ucmd.find("RRRE.EXE") != std::string::npos) return "RRRE";
    }
    return "Default";
}

void FfbEngine::create_default_profiles() {
    save_profile("Default", 85, 0, 900, 15, 10, 0);
    save_profile("LMU",     85, 0, 540, 15, 10, 0);
    save_profile("ACC",     85, 0, 540, 15, 10, 0);
    save_profile("AC",      85, 0, 900, 12,  8, 0);
    save_profile("RF2",     85, 0, 540, 15, 10, 0);
    save_profile("AMS2",    85, 0, 540, 15, 10, 0);
    save_profile("RRRE",    85, 0, 540, 15, 10, 0);
    last_status_ = "Profili base creati (Default, LMU, ACC, AC, RF2, AMS2, RRRE)!";
}


void FfbEngine::apply_pedal_calibration() {
    auto eval_curve = [](float raw, const PedalCurve& c) -> float {
        float v = c.invert ? (1.0f - raw) : raw;
        float lo = std::clamp(c.dz_min_pct / 100.0f, 0.0f, 0.45f);
        float hi = std::clamp(c.dz_max_pct / 100.0f, lo + 0.10f, 1.0f);
        float norm = std::clamp((v - lo) / (hi - lo), 0.0f, 1.0f);
        float g = std::clamp(c.gamma, 0.40f, 3.00f);
        return std::pow(norm, g);
    };
    state_.clutch_cal   = eval_curve(state_.clutch_norm, pedal_curves[0]);
    state_.brake_cal    = eval_curve(state_.brake_norm, pedal_curves[1]);
    state_.throttle_cal = eval_curve(state_.throttle_norm, pedal_curves[2]);
    emit_virtual_pedals();
}

bool FfbEngine::set_virtual_pedals_enabled(bool enable) {
    if (!enable) {
        if (uinput_fd_ >= 0) {
            ::ioctl(uinput_fd_, UI_DEV_DESTROY);
            ::close(uinput_fd_);
            uinput_fd_ = -1;
            last_status_ = "Pedali Virtuali uinput disattivati.";
        }
        return true;
    }
    if (uinput_fd_ >= 0) return true;

    int fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) {
        last_status_ = "Errore apertura /dev/uinput (esegui install.sh udev-rules).";
        return false;
    }

    ::ioctl(fd, UI_SET_EVBIT, EV_ABS);
    ::ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ::ioctl(fd, UI_SET_KEYBIT, BTN_TRIGGER);

    for (int code : {ABS_Z, ABS_RZ, ABS_Y}) {
        ::ioctl(fd, UI_SET_ABSBIT, code);
        uinput_abs_setup abs_setup{};
        abs_setup.code = static_cast<uint16_t>(code);
        abs_setup.absinfo.minimum = 0;
        abs_setup.absinfo.maximum = 65535;
        ::ioctl(fd, UI_ABS_SETUP, &abs_setup);
    }

    uinput_setup usetup{};
    usetup.id.bustype = BUS_USB;
    usetup.id.vendor  = 0x1209;
    usetup.id.product = 0x0501;
    std::snprintf(usetup.name, UINPUT_MAX_NAME_SIZE, "OSW Virtual Calibrated Pedals");

    if (::ioctl(fd, UI_DEV_SETUP, &usetup) < 0 || ::ioctl(fd, UI_DEV_CREATE) < 0) {
        ::close(fd);
        last_status_ = "Errore creazione dispositivo virtuale uinput.";
        return false;
    }

    uinput_fd_ = fd;
    last_status_ = "Pedali Virtuali uinput attivi: 'OSW Virtual Calibrated Pedals'!";
    return true;
}

void FfbEngine::emit_virtual_pedals() {
    if (uinput_fd_ < 0) return;
    struct input_event ev[4]{};
    ev[0] = { {}, EV_ABS, ABS_Z,  static_cast<int32_t>(std::lround(state_.clutch_cal   * 65535.0f)) };
    ev[1] = { {}, EV_ABS, ABS_RZ, static_cast<int32_t>(std::lround(state_.brake_cal    * 65535.0f)) };
    ev[2] = { {}, EV_ABS, ABS_Y,  static_cast<int32_t>(std::lround(state_.throttle_cal * 65535.0f)) };
    ev[3] = { {}, EV_SYN, SYN_REPORT, 0 };
    ssize_t wr = ::write(uinput_fd_, ev, sizeof(ev));
    (void)wr;
}

bool FfbEngine::is_pidff_module_loaded() const {
    std::ifstream f("/proc/modules");
    std::string line;
    while (std::getline(f, line)) {
        if (line.find("pidff") != std::string::npos) return true;
    }
    return false;
}

std::string FfbEngine::build_diagnostic_report(int gain, int autocenter, int range, int damper, int friction, int spring) const {
    std::string rep = "=== OpenSimWheel FFB Control v1.1.0 Diagnostic Report ===\n";
    rep += std::string("Kernel PIDFF Module: ") + (is_pidff_module_loaded() ? "LOADED\n" : "NOT DETECTED\n");
    rep += std::string("Virtual uinput Pedals: ") + (uinput_fd_ >= 0 ? "ACTIVE\n" : "OFF\n");
    rep += "Settings: Gain=" + std::to_string(gain) + "% Auto=" + std::to_string(autocenter) + "% Range=" + std::to_string(range) + "\n";
    for (size_t i = 0; i < devices_.size(); ++i) {
        const auto& d = devices_[i];
        rep += "  [" + std::to_string(i) + "] " + d.name + " (" + d.vid + ":" + d.pid + ") [" + d.event_path + "]\n";
    }
    return rep;
}

void FfbEngine::save_button_labels() const {
    std::error_code ec;
    fs::path dir = fs::path(std::getenv("HOME") ? std::getenv("HOME") : ".") / ".config/opensimwheel-ffb";
    fs::create_directories(dir, ec);
    std::ofstream out(dir / "button_labels.ini");
    if (!out.is_open()) return;
    for (int i = 0; i < 96; ++i) {
        if (!button_labels[i].empty()) out << (i + 1) << "=" << button_labels[i] << "\n";
    }
}

void FfbEngine::load_button_labels() {
    fs::path p = fs::path(std::getenv("HOME") ? std::getenv("HOME") : ".") / ".config/opensimwheel-ffb/button_labels.ini";
    std::ifstream in(p);
    if (!in.is_open()) return;
    std::string line;
    while (std::getline(in, line)) {
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        int num = std::atoi(trim_str(line.substr(0, eq)).c_str());
        if (num >= 1 && num <= 96) button_labels[num - 1] = trim_str(line.substr(eq + 1));
    }
}

} // namespace osw_ffb
