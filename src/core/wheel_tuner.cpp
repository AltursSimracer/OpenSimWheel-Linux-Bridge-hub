#include "osw/wheel_tuner.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <vector>

#ifndef _WIN32
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace osw {

namespace {
#ifndef _WIN32
inline bool test_bit(std::size_t bit, const unsigned long* array) {
    return (array[bit / (sizeof(long) * 8)] >> (bit % (sizeof(long) * 8))) & 1UL;
}
#endif
} // namespace

double WheelTuner::now_sec() noexcept {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

WheelTuner::~WheelTuner() {
    close_evdev();
}

void WheelTuner::rescan_devices() {
    close_evdev();
    evdev_name_ = "Nessun volante rilevato";
    pedals_name_ = "Nessuna pedaliera rilevata";
    ensure_evdev_open();
    ensure_pedals_open();
}

void WheelTuner::close_evdev() noexcept {
#ifndef _WIN32
    if (evdev_fd_ >= 0) {
        if (ac_spring_id_ >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(ac_spring_id_); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            ::ioctl(evdev_fd_, EVIOCRMFF, ac_spring_id_);
            ac_spring_id_ = -1;
        }
        if (ac_damper_id_ >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(ac_damper_id_); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            ::ioctl(evdev_fd_, EVIOCRMFF, ac_damper_id_);
            ac_damper_id_ = -1;
        }
        if (soft_lock_id_ >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(soft_lock_id_); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            ::ioctl(evdev_fd_, EVIOCRMFF, soft_lock_id_);
            soft_lock_id_ = -1;
        }
        if (idle_spring_id_ >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(idle_spring_id_); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            ::ioctl(evdev_fd_, EVIOCRMFF, idle_spring_id_);
            idle_spring_id_ = -1;
        }
        ::close(evdev_fd_);
        evdev_fd_ = -1;
    }
    if (pedals_fd_ >= 0) {
        ::close(pedals_fd_);
        pedals_fd_ = -1;
    }
#endif
}

void WheelTuner::load_from_config(const IniConfig& cfg) {
    hw_angle_deg       = cfg.get_int("WHEEL_TUNER", "hw_angle_deg", 540);
    hw_torque_pct      = cfg.get_int("WHEEL_TUNER", "hw_torque_pct", 100);
    led_start_pct      = cfg.get_int("WHEEL_TUNER", "led_start_pct", 40);
    led_shift_pct      = cfg.get_int("WHEEL_TUNER", "led_shift_pct", 94);
    soft_lock_enabled  = (cfg.get_int("WHEEL_TUNER", "soft_lock_enabled", 1) != 0);
    soft_lock_strength = cfg.get_int("WHEEL_TUNER", "soft_lock_strength", 80);
    auto_center_on_start = (cfg.get_int("WHEEL_TUNER", "auto_center_on_start", 1) != 0);
    idle_spring_enabled  = (cfg.get_int("WHEEL_TUNER", "idle_spring_enabled", 0) != 0);
    idle_spring_strength = cfg.get_int("WHEEL_TUNER", "idle_spring_strength", 35);

    try { sw_offset_deg = std::stof(cfg.get("WHEEL_TUNER", "sw_offset_deg", "0.0")); }
    catch (...) { sw_offset_deg = 0.0f; }

    for (std::size_t i = 0; i < 3; ++i) {
        const std::string pfx = "pedal_" + std::to_string(i) + "_";
        pedals[i].cal_min = cfg.get_int("WHEEL_TUNER", pfx + "min", -1);
        pedals[i].cal_max = cfg.get_int("WHEEL_TUNER", pfx + "max", -1);
        try { pedals[i].dz_low  = std::stof(cfg.get("WHEEL_TUNER", pfx + "dz_low", "0.02")); } catch (...) { pedals[i].dz_low = 0.02f; }
        try { pedals[i].dz_high = std::stof(cfg.get("WHEEL_TUNER", pfx + "dz_high", "0.01")); } catch (...) { pedals[i].dz_high = 0.01f; }
        try { pedals[i].gamma   = std::clamp(std::stof(cfg.get("WHEEL_TUNER", pfx + "gamma", "1.00")), 0.40f, 3.00f); } catch (...) { pedals[i].gamma = 1.0f; }
    }
}

void WheelTuner::save_to_config(IniConfig& cfg, const std::string& cfg_path) const {
    cfg.set("WHEEL_TUNER", "hw_angle_deg", std::to_string(hw_angle_deg));
    cfg.set("WHEEL_TUNER", "hw_torque_pct", std::to_string(hw_torque_pct));
    cfg.set("WHEEL_TUNER", "led_start_pct", std::to_string(led_start_pct));
    cfg.set("WHEEL_TUNER", "led_shift_pct", std::to_string(led_shift_pct));
    cfg.set("WHEEL_TUNER", "soft_lock_enabled", soft_lock_enabled ? "1" : "0");
    cfg.set("WHEEL_TUNER", "soft_lock_strength", std::to_string(soft_lock_strength));
    cfg.set("WHEEL_TUNER", "auto_center_on_start", auto_center_on_start ? "1" : "0");
    cfg.set("WHEEL_TUNER", "idle_spring_enabled", idle_spring_enabled ? "1" : "0");
    cfg.set("WHEEL_TUNER", "idle_spring_strength", std::to_string(idle_spring_strength));

    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(sw_offset_deg));
    cfg.set("WHEEL_TUNER", "sw_offset_deg", buf);

    for (std::size_t i = 0; i < 3; ++i) {
        const std::string pfx = "pedal_" + std::to_string(i) + "_";
        cfg.set("WHEEL_TUNER", pfx + "min", std::to_string(pedals[i].cal_min));
        cfg.set("WHEEL_TUNER", pfx + "max", std::to_string(pedals[i].cal_max));
        std::snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(pedals[i].dz_low));
        cfg.set("WHEEL_TUNER", pfx + "dz_low", buf);
        std::snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(pedals[i].dz_high));
        cfg.set("WHEEL_TUNER", pfx + "dz_high", buf);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(pedals[i].gamma));
        cfg.set("WHEEL_TUNER", pfx + "gamma", buf);
    }
    (void)cfg.save(cfg_path);
}

void WheelTuner::ensure_evdev_open() {
#ifndef _WIN32
    if (evdev_fd_ >= 0) return;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/dev/input/by-id", ec)) {
        const std::string fname = entry.path().filename().string();
        if (fname.find("event-joystick") == std::string::npos) continue;
        if (fname.find("CB1") != std::string::npos || fname.find("Pedals") != std::string::npos) continue;
        const int fd = ::open(entry.path().c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) {
            struct input_absinfo absx{};
            if (::ioctl(fd, EVIOCGABS(ABS_X), &absx) == 0 && absx.maximum > absx.minimum) {
                evdev_fd_ = fd;
                abs_min_ = absx.minimum;
                abs_max_ = absx.maximum;
                raw_x_ = absx.value;
                char name[128] = "Wheel Base";
                (void)::ioctl(fd, EVIOCGNAME(sizeof(name)), name);
                evdev_name_ = name;
                return;
            }
            ::close(fd);
        }
    }
#endif
}

void WheelTuner::ensure_pedals_open() {
#ifndef _WIN32
    if (pedals_fd_ >= 0) return;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/dev/input/by-id", ec)) {
        const std::string fname = entry.path().filename().string();
        if (fname.find("event") == std::string::npos) continue;
        if (fname.find("kbd") != std::string::npos || fname.find("mouse") != std::string::npos) continue;
        if (fname.find("CB1") != std::string::npos || fname.find("VD10") != std::string::npos) continue;
        if (fname.find("Pedal") == std::string::npos && fname.find("pedal") == std::string::npos &&
            fname.find("Heusinkveld") == std::string::npos && fname.find("Fanatec") == std::string::npos &&
            fname.find("Simjack") == std::string::npos && fname.find("Simsonn") == std::string::npos) {
            continue;
        }

        const int fd = ::open(entry.path().c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) {
            unsigned long abs_bits[(ABS_MAX / (sizeof(long) * 8)) + 1]{};
            if (::ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) >= 0) {
                std::vector<int> found_codes;
                const int candidates[] = {ABS_Z, ABS_RZ, ABS_Y, ABS_X, ABS_RX, ABS_RY, ABS_THROTTLE, ABS_BRAKE, ABS_GAS, ABS_MISC};
                for (int c : candidates) {
                    if (test_bit(static_cast<std::size_t>(c), abs_bits)) {
                        struct input_absinfo ai{};
                        if (::ioctl(fd, EVIOCGABS(static_cast<unsigned int>(c)), &ai) == 0 && ai.maximum > ai.minimum) {
                            if (std::find(found_codes.begin(), found_codes.end(), c) == found_codes.end()) {
                                found_codes.push_back(c);
                            }
                        }
                    }
                }
                if (!found_codes.empty()) {
                    pedals_fd_ = fd;
                    char name[128] = "Sim Pedals";
                    (void)::ioctl(fd, EVIOCGNAME(sizeof(name)), name);
                    pedals_name_ = name;
                    for (std::size_t i = 0; i < 3 && i < found_codes.size(); ++i) {
                        struct input_absinfo ai{};
                        ::ioctl(fd, EVIOCGABS(static_cast<unsigned int>(found_codes[i])), &ai);
                        pedals[i].code = found_codes[i];
                        pedals[i].hw_min = ai.minimum;
                        pedals[i].hw_max = ai.maximum;
                        pedals[i].raw = ai.value;
                        if (pedals[i].cal_min < ai.minimum || pedals[i].cal_min >= ai.maximum) pedals[i].cal_min = ai.minimum;
                        if (pedals[i].cal_max <= pedals[i].cal_min || pedals[i].cal_max > ai.maximum) pedals[i].cal_max = ai.maximum;
                    }
                    return;
                }
            }
            ::close(fd);
        }
    }
#endif
}

void WheelTuner::poll_evdev() {
#ifndef _WIN32
    ensure_evdev_open();
    if (evdev_fd_ < 0) return;
    struct input_event ev{};
    while (::read(evdev_fd_, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
        if (ev.type == EV_ABS && ev.code == ABS_X) {
            raw_x_ = ev.value;
        }
    }
    const double mid = 0.5 * (static_cast<double>(abs_min_) + static_cast<double>(abs_max_));
    const double half = std::max(1.0, 0.5 * (static_cast<double>(abs_max_) - static_cast<double>(abs_min_)));
    steer_norm_ = std::clamp(static_cast<float>((static_cast<double>(raw_x_) - mid) / half), -1.0f, 1.0f);
#endif
}

void WheelTuner::poll_pedals() {
#ifndef _WIN32
    ensure_pedals_open();
    if (pedals_fd_ < 0) return;
    struct input_event ev{};
    while (::read(pedals_fd_, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
        if (ev.type == EV_ABS) {
            for (std::size_t i = 0; i < 3; ++i) {
                if (pedals[i].code == ev.code) {
                    pedals[i].raw = ev.value;
                }
            }
        }
    }
    for (std::size_t i = 0; i < 3; ++i) {
        if (pedals[i].code < 0) {
            pedals[i].norm = 0.0f;
            continue;
        }
        const float span = std::max(1.0f, static_cast<float>(pedals[i].cal_max - pedals[i].cal_min));
        float pct = std::clamp(static_cast<float>(pedals[i].raw - pedals[i].cal_min) / span, 0.0f, 1.0f);
        const float usable = std::max(0.05f, 1.0f - pedals[i].dz_low - pedals[i].dz_high);
        pct = std::clamp((pct - pedals[i].dz_low) / usable, 0.0f, 1.0f);
        const float g = std::clamp(pedals[i].gamma, 0.40f, 3.00f);
        pedals[i].norm = std::pow(pct, g);
    }
#endif
}

void WheelTuner::update_soft_lock(float cur_live_deg) {
#ifndef _WIN32
    if (evdev_fd_ < 0 || ac_running_) return;

    const float half_lock = static_cast<float>(hw_angle_deg) * 0.5f;
    const float over = std::abs(cur_live_deg) - half_lock;

    if (!soft_lock_enabled || over <= 0.0f) {
        if (soft_lock_active_ && soft_lock_id_ >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(soft_lock_id_); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            soft_lock_active_ = false;
        }
        return;
    }

    const float ramp = std::clamp(over / 25.0f, 0.15f, 1.0f);
    const int mag = static_cast<int>(ramp * (static_cast<float>(soft_lock_strength) / 100.0f) * 32000.0f);

    struct ff_effect eff{};
    eff.id = static_cast<int16_t>(soft_lock_id_);
    eff.type = FF_CONSTANT;
    eff.direction = (cur_live_deg > 0.0f) ? 0xC000 : 0x4000;
    eff.replay.length = 500;
    eff.u.constant.level = static_cast<int16_t>(std::clamp(mag, 0, 32767));

    if (::ioctl(evdev_fd_, EVIOCSFF, &eff) >= 0) {
        soft_lock_id_ = eff.id;
        struct input_event play{};
        play.type = EV_FF; play.code = static_cast<uint16_t>(soft_lock_id_); play.value = 1;
        (void)::write(evdev_fd_, &play, sizeof(play));
        soft_lock_active_ = true;
    }
#else
    (void)cur_live_deg;
#endif
}

void WheelTuner::pulse_ffb_test() {
#ifndef _WIN32
    ensure_evdev_open();
    if (evdev_fd_ < 0) {
        status_msg_ = "[ERR] Base volante non rilevata su evdev";
        return;
    }
    struct ff_effect eff{};
    eff.id = -1;
    eff.type = FF_CONSTANT;
    eff.direction = 0x4000;
    eff.replay.length = 220;
    eff.u.constant.level = 11000;
    if (::ioctl(evdev_fd_, EVIOCSFF, &eff) >= 0) {
        struct input_event play{};
        play.type = EV_FF;
        play.code = static_cast<uint16_t>(eff.id);
        play.value = 1;
        (void)::write(evdev_fd_, &play, sizeof(play));
        status_msg_ = "[OK] Impulso FFB inviato!";
    }
#endif
}

void WheelTuner::start_ffb_autocenter() {
#ifndef _WIN32
    ensure_evdev_open();
    if (evdev_fd_ < 0) {
        status_msg_ = "[ERR] Base volante non rilevata su evdev";
        return;
    }
    auto rm_eff = [&](int& id) {
        if (id >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(id); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            ::ioctl(evdev_fd_, EVIOCRMFF, id);
            id = -1;
        }
    };
    rm_eff(ac_spring_id_);
    rm_eff(ac_damper_id_);

    struct ff_effect damp{};
    damp.id = -1;
    damp.type = FF_DAMPER;
    damp.direction = 0x4000;
    damp.replay.length = 0;
    damp.u.condition[0].right_saturation = 0x7FFF;
    damp.u.condition[0].left_saturation  = 0x7FFF;
    damp.u.condition[0].right_coeff      = 0x6800;
    damp.u.condition[0].left_coeff       = 0x6800;
    if (::ioctl(evdev_fd_, EVIOCSFF, &damp) >= 0) {
        ac_damper_id_ = damp.id;
        struct input_event play{};
        play.type = EV_FF; play.code = static_cast<uint16_t>(ac_damper_id_); play.value = 1;
        (void)::write(evdev_fd_, &play, sizeof(play));
    }

    const double now = now_sec();
    ac_running_ = true;
    ac_phase_ = 1;
    ac_start_ts_ = now;
    ac_prev_ts_ = now;
    ac_centered_since_ = 0.0;
    ac_vel_filt_ = 0.0f;
    ac_prev_deg_ = live_deg();
    status_msg_ = "[AUTO] Centratura smorzata (Damper attivo)...";
#endif
}

void WheelTuner::update_ffb_autocenter(MultiProtocolRouter& router, IniConfig& cfg, const std::string& cfg_path) {
#ifndef _WIN32
    if (!ac_running_ || evdev_fd_ < 0) return;
    const double now = now_sec();
    const double el = now - ac_start_ts_;
    const float cur_deg = live_deg();

    auto rm_eff = [&](int& id) {
        if (id >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(id); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            ::ioctl(evdev_fd_, EVIOCRMFF, id);
            id = -1;
        }
    };

    if (ac_phase_ == 1) {
        const double dt = std::clamp(now - ac_prev_ts_, 0.005, 0.05);
        const float raw_vel = (cur_deg - ac_prev_deg_) / static_cast<float>(dt);
        ac_vel_filt_ = ac_vel_filt_ * 0.80f + raw_vel * 0.20f;
        ac_prev_deg_ = cur_deg;
        ac_prev_ts_ = now;

        const float abs_deg = std::abs(cur_deg);
        if (abs_deg <= 2.5f && std::abs(ac_vel_filt_) <= 12.0f) {
            if (ac_centered_since_ <= 0.0) ac_centered_since_ = now;
        } else {
            ac_centered_since_ = 0.0;
        }

        const bool settled = (ac_centered_since_ > 0.0 && (now - ac_centered_since_) >= 0.35);
        if (settled || el >= 5.5) {
            rm_eff(ac_spring_id_);
            rm_eff(ac_damper_id_);
            ac_phase_ = 2;
            ac_start_ts_ = now;
            return;
        }

        float cmd = 0.0f;
        if (abs_deg > 2.0f) {
            const float ramp = std::clamp(static_cast<float>(el) / 0.8f, 0.1f, 1.0f);
            const float pull = std::clamp(cur_deg / 60.0f, -1.0f, 1.0f) * 0.15f;
            const float brake = std::clamp(ac_vel_filt_ / 90.0f, -1.0f, 1.0f) * 0.14f;
            cmd = std::clamp((pull + brake) * ramp, -0.18f, 0.18f);
        }

        struct ff_effect eff{};
        eff.id = static_cast<int16_t>(ac_spring_id_);
        eff.type = FF_CONSTANT;
        eff.direction = 0x4000;
        eff.replay.length = 0;
        eff.u.constant.level = static_cast<int16_t>(std::clamp(cmd * 32767.0f, -32767.0f, 32767.0f));

        if (::ioctl(evdev_fd_, EVIOCSFF, &eff) >= 0) {
            const bool first_start = (ac_spring_id_ < 0);
            ac_spring_id_ = eff.id;
            if (first_start) {
                struct input_event play{};
                play.type = EV_FF; play.code = static_cast<uint16_t>(ac_spring_id_); play.value = 1;
                (void)::write(evdev_fd_, &play, sizeof(play));
            }
        }
    } else if (ac_phase_ == 2 && el >= 0.15) {
        (void)router.write_pxn_hardware_center();
        sw_offset_deg = 0.0f;
        save_to_config(cfg, cfg_path);
        ac_running_ = false;
        ac_phase_ = 0;
        status_msg_ = "[OK] Auto-centratura completata e Zero 0.0° salvato!";
    }
#else
    (void)router; (void)cfg; (void)cfg_path;
#endif
}


void WheelTuner::update_idle_spring(float cur_live_deg) {
#ifndef _WIN32
    if (evdev_fd_ < 0 || ac_running_) return;
    if (!idle_spring_enabled || std::abs(cur_live_deg) <= 1.0f) {
        if (idle_spring_active_ && idle_spring_id_ >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(idle_spring_id_); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            idle_spring_active_ = false;
        }
        return;
    }

    const float half_ang = std::max(90.0f, static_cast<float>(hw_angle_deg) * 0.5f);
    const float ratio = std::clamp(std::abs(cur_live_deg) / (half_ang * 0.35f), 0.08f, 1.0f);
    const int mag = static_cast<int>(ratio * (static_cast<float>(idle_spring_strength) / 100.0f) * 28000.0f);

    struct ff_effect eff{};
    eff.id = static_cast<int16_t>(idle_spring_id_);
    eff.type = FF_CONSTANT;
    eff.direction = (cur_live_deg > 0.0f) ? 0xC000 : 0x4000;
    eff.replay.length = 500;
    eff.u.constant.level = static_cast<int16_t>(std::clamp(mag, 0, 32767));

    if (::ioctl(evdev_fd_, EVIOCSFF, &eff) >= 0) {
        idle_spring_id_ = eff.id;
        struct input_event play{};
        play.type = EV_FF; play.code = static_cast<uint16_t>(idle_spring_id_); play.value = 1;
        (void)::write(evdev_fd_, &play, sizeof(play));
        idle_spring_active_ = true;
    }
#else
    (void)cur_live_deg;
#endif
}

void WheelTuner::tick(MultiProtocolRouter& router, IniConfig& cfg, const std::string& cfg_path) {
    poll_evdev();
    poll_pedals();
    if (evdev_fd_ >= 0 && auto_center_on_start && !startup_ac_done_ && !ac_running_) {
        startup_ac_done_ = true;
        start_ffb_autocenter();
    }
    update_ffb_autocenter(router, cfg, cfg_path);
    const float d = live_deg();
    update_soft_lock(d);
    update_idle_spring(d);
}


} // namespace osw
