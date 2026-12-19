#include "osw/wheel_tuner.hpp"
#include "osw/cockpit_theme.hpp"
#include "imgui.h"
#include <algorithm>
#include <array>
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

WheelTuner::~WheelTuner() {
    close_evdev();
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
        if (soft_lock_id_ >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(soft_lock_id_); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            ::ioctl(evdev_fd_, EVIOCRMFF, soft_lock_id_);
            soft_lock_id_ = -1;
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
    hw_angle_deg_       = cfg.get_int("WHEEL_TUNER", "hw_angle_deg", 540);
    hw_torque_pct_      = cfg.get_int("WHEEL_TUNER", "hw_torque_pct", 100);
    led_start_pct_      = cfg.get_int("WHEEL_TUNER", "led_start_pct", 40);
    led_shift_pct_      = cfg.get_int("WHEEL_TUNER", "led_shift_pct", 94);
    soft_lock_enabled_  = (cfg.get_int("WHEEL_TUNER", "soft_lock_enabled", 1) != 0);
    soft_lock_strength_ = cfg.get_int("WHEEL_TUNER", "soft_lock_strength", 80);

    try { sw_offset_deg_ = std::stof(cfg.get("WHEEL_TUNER", "sw_offset_deg", "0.0")); }
    catch (...) { sw_offset_deg_ = 0.0f; }

    for (std::size_t i = 0; i < 3; ++i) {
        const std::string pfx = "pedal_" + std::to_string(i) + "_";
        pedals_[i].cal_min = cfg.get_int("WHEEL_TUNER", pfx + "min", -1);
        pedals_[i].cal_max = cfg.get_int("WHEEL_TUNER", pfx + "max", -1);
        try { pedals_[i].dz_low  = std::stof(cfg.get("WHEEL_TUNER", pfx + "dz_low", "0.02")); } catch (...) { pedals_[i].dz_low = 0.02f; }
        try { pedals_[i].dz_high = std::stof(cfg.get("WHEEL_TUNER", pfx + "dz_high", "0.01")); } catch (...) { pedals_[i].dz_high = 0.01f; }
    }
}

void WheelTuner::save_to_config(IniConfig& cfg, const std::string& cfg_path) const {
    cfg.set("WHEEL_TUNER", "hw_angle_deg", std::to_string(hw_angle_deg_));
    cfg.set("WHEEL_TUNER", "hw_torque_pct", std::to_string(hw_torque_pct_));
    cfg.set("WHEEL_TUNER", "led_start_pct", std::to_string(led_start_pct_));
    cfg.set("WHEEL_TUNER", "led_shift_pct", std::to_string(led_shift_pct_));
    cfg.set("WHEEL_TUNER", "soft_lock_enabled", soft_lock_enabled_ ? "1" : "0");
    cfg.set("WHEEL_TUNER", "soft_lock_strength", std::to_string(soft_lock_strength_));

    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(sw_offset_deg_));
    cfg.set("WHEEL_TUNER", "sw_offset_deg", buf);

    for (std::size_t i = 0; i < 3; ++i) {
        const std::string pfx = "pedal_" + std::to_string(i) + "_";
        cfg.set("WHEEL_TUNER", pfx + "min", std::to_string(pedals_[i].cal_min));
        cfg.set("WHEEL_TUNER", pfx + "max", std::to_string(pedals_[i].cal_max));
        std::snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(pedals_[i].dz_low));
        cfg.set("WHEEL_TUNER", pfx + "dz_low", buf);
        std::snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(pedals_[i].dz_high));
        cfg.set("WHEEL_TUNER", pfx + "dz_high", buf);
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
                        pedals_[i].code = found_codes[i];
                        pedals_[i].hw_min = ai.minimum;
                        pedals_[i].hw_max = ai.maximum;
                        pedals_[i].raw = ai.value;
                        if (pedals_[i].cal_min < ai.minimum || pedals_[i].cal_min >= ai.maximum) pedals_[i].cal_min = ai.minimum;
                        if (pedals_[i].cal_max <= pedals_[i].cal_min || pedals_[i].cal_max > ai.maximum) pedals_[i].cal_max = ai.maximum;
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
                if (pedals_[i].code == ev.code) {
                    pedals_[i].raw = ev.value;
                }
            }
        }
    }
    for (std::size_t i = 0; i < 3; ++i) {
        if (pedals_[i].code < 0) {
            pedals_[i].norm = 0.0f;
            continue;
        }
        const float span = std::max(1.0f, static_cast<float>(pedals_[i].cal_max - pedals_[i].cal_min));
        float pct = std::clamp(static_cast<float>(pedals_[i].raw - pedals_[i].cal_min) / span, 0.0f, 1.0f);
        const float usable = std::max(0.05f, 1.0f - pedals_[i].dz_low - pedals_[i].dz_high);
        pct = std::clamp((pct - pedals_[i].dz_low) / usable, 0.0f, 1.0f);
        pedals_[i].norm = pct;
    }
#endif
}

void WheelTuner::update_soft_lock(float live_deg) {
#ifndef _WIN32
    if (evdev_fd_ < 0 || ac_running_) return;

    const float half_lock = static_cast<float>(hw_angle_deg_) * 0.5f;
    const float over = std::abs(live_deg) - half_lock;

    if (!soft_lock_enabled_ || over <= 0.0f) {
        if (soft_lock_active_ && soft_lock_id_ >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(soft_lock_id_); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            soft_lock_active_ = false;
        }
        return;
    }

    const float ramp = std::clamp(over / 25.0f, 0.15f, 1.0f);
    const int mag = static_cast<int>(ramp * (static_cast<float>(soft_lock_strength_) / 100.0f) * 32000.0f);

    struct ff_effect eff{};
    eff.id = static_cast<int16_t>(soft_lock_id_);
    eff.type = FF_CONSTANT;
    eff.direction = (live_deg > 0.0f) ? 0xC000 : 0x4000;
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
    (void)live_deg;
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

    // 1. Inserisce smorzatore viscoso hardware (FF_DAMPER) per eliminare ogni rimbalzo/inerzia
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

    const double now = ImGui::GetTime();
    ac_running_ = true;
    ac_phase_ = 1;
    ac_start_ts_ = now;
    ac_prev_ts_ = now;
    ac_centered_since_ = 0.0;
    ac_vel_filt_ = 0.0f;
    ac_prev_deg_ = steer_norm_ * (static_cast<float>(hw_angle_deg_) * 0.5f) - sw_offset_deg_;
    status_msg_ = "[AUTO] Centratura smorzata (Damper attivo)...";
#endif
}

void WheelTuner::update_ffb_autocenter(MultiProtocolRouter& router, IniConfig& cfg, const std::string& cfg_path) {
#ifndef _WIN32
    if (!ac_running_ || evdev_fd_ < 0) return;
    const double now = ImGui::GetTime();
    const double el = now - ac_start_ts_;
    const float cur_deg = steer_norm_ * (static_cast<float>(hw_angle_deg_) * 0.5f) - sw_offset_deg_;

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

        // Richiamo puro verso 0° + freno viscoso puro (zero inversioni brusche!)
        float cmd = 0.0f;
        if (abs_deg > 2.0f) {
            const float ramp = std::clamp(static_cast<float>(el) / 0.8f, 0.1f, 1.0f);
            // Spinge solo verso 0° (polarità PXN: +cur_deg spinge verso 0)
            const float pull = std::clamp(cur_deg / 60.0f, -1.0f, 1.0f) * 0.15f;
            // Freno puro proporzionale alla velocità attuale per evitare sbandierate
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
        sw_offset_deg_ = 0.0f;
        save_to_config(cfg, cfg_path);
        ac_running_ = false;
        ac_phase_ = 0;
        status_msg_ = "[OK] Auto-centratura completata e Zero 0.0° salvato!";
    }
#else
    (void)router; (void)cfg; (void)cfg_path;
#endif
}

void WheelTuner::render_imgui_panel(MultiProtocolRouter& router, IniConfig& cfg, const std::string& cfg_path, std::string_view lang) {
    poll_evdev();
    poll_pedals();
    update_ffb_autocenter(router, cfg, cfg_path);

    const float raw_deg = steer_norm_ * (static_cast<float>(hw_angle_deg_) * 0.5f);
    const float live_deg = raw_deg - sw_offset_deg_;
    update_soft_lock(live_deg);

    osw::theme::draw_cockpit_banner(
        "OSW WHEEL ALIGNMENT & HARDWARE TUNER",
        evdev_name_.c_str(),
        evdev_fd_ >= 0
    );

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = 86.0f;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), IM_COL32(13, 18, 26, 255), 8.0f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), soft_lock_active_ ? IM_COL32(255, 70, 70, 220) : IM_COL32(0, 200, 240, 110), 8.0f, 0, 1.5f);

    const ImVec2 center(p.x + 50.0f, p.y + h * 0.5f);
    const float r = 28.0f;
    dl->AddCircle(center, r, IM_COL32(75, 92, 115, 255), 36, 4.0f);
    const float rad = (live_deg - 90.0f) * 0.01745329f;
    const ImVec2 top_mark(center.x + std::cos(rad) * r, center.y + std::sin(rad) * r);
    dl->AddLine(center, top_mark, IM_COL32(0, 229, 255, 255), 3.0f);
    dl->AddCircleFilled(top_mark, 4.0f, IM_COL32(255, 65, 65, 255));

    const ImVec2 cc(p.x + w - 72.0f, p.y + h * 0.5f);
    const float w_ang = steer_norm_ * 0.55f;
    auto draw_tyre = [&](ImVec2 wc, float ang) {
        const float hw = 10.0f, hh = 4.0f, ca = std::cos(ang), sa = std::sin(ang);
        ImVec2 pts[4] = {
            ImVec2(wc.x + (-hw * ca + hh * sa), wc.y + (-hw * sa - hh * ca)),
            ImVec2(wc.x + ( hw * ca + hh * sa), wc.y + ( hw * sa - hh * ca)),
            ImVec2(wc.x + ( hw * ca - hh * sa), wc.y + ( hw * sa + hh * ca)),
            ImVec2(wc.x + (-hw * ca - hh * sa), wc.y + (-hw * sa + hh * ca))
        };
        dl->AddQuadFilled(pts[0], pts[1], pts[2], pts[3], IM_COL32(25, 30, 38, 255));
        dl->AddQuad(pts[0], pts[1], pts[2], pts[3], IM_COL32(0, 229, 255, 220), 1.3f);
    };
    dl->AddLine(ImVec2(cc.x - 24.0f, cc.y - 18.0f), ImVec2(cc.x - 24.0f, cc.y + 18.0f), IM_COL32(110, 125, 145, 255), 2.0f);
    dl->AddLine(ImVec2(cc.x + 24.0f, cc.y - 18.0f), ImVec2(cc.x + 24.0f, cc.y + 18.0f), IM_COL32(110, 125, 145, 255), 2.0f);
    draw_tyre(ImVec2(cc.x - 24.0f, cc.y - 19.0f), 0.0f);
    draw_tyre(ImVec2(cc.x - 24.0f, cc.y + 19.0f), 0.0f);
    draw_tyre(ImVec2(cc.x + 24.0f, cc.y - 19.0f), w_ang);
    draw_tyre(ImVec2(cc.x + 24.0f, cc.y + 19.0f), w_ang);
    dl->AddRectFilled(ImVec2(cc.x - 32.0f, cc.y - 10.0f), ImVec2(cc.x + 32.0f, cc.y + 10.0f), IM_COL32(0, 155, 195, 210), 4.0f);

    char deg_txt[80];
    std::snprintf(deg_txt, sizeof(deg_txt), "ANGOLO: %+.1f deg  (Trim: %+.1f°)", static_cast<double>(live_deg), static_cast<double>(sw_offset_deg_));
    dl->AddText(ImVec2(p.x + 94.0f, p.y + 12.0f), IM_COL32(245, 250, 255, 255), deg_txt);
    char lock_txt[80];
    std::snprintf(lock_txt, sizeof(lock_txt), "Range: %d deg  |  Forza: %d%%  |  Soft-Lock: %s",
                  hw_angle_deg_, hw_torque_pct_, soft_lock_enabled_ ? "ON" : "OFF");
    dl->AddText(ImVec2(p.x + 94.0f, p.y + 34.0f), IM_COL32(150, 215, 240, 230), lock_txt);

    const bool centered = std::abs(live_deg) <= 0.5f;
    const char* state_str = soft_lock_active_ ? "FINE-CORSA SOFT-LOCK ATTIVO!" :
                            (centered ? "ALLINEATO AL CENTRO (0.0°)" : "FUORI CENTRO -> PREMI CENTRA O USA TRIM");
    const ImU32 state_col = soft_lock_active_ ? IM_COL32(255, 80, 80, 255) :
                            (centered ? IM_COL32(55, 235, 120, 255) : IM_COL32(250, 190, 50, 255));
    dl->AddText(ImVec2(p.x + 94.0f, p.y + 56.0f), state_col, state_str);
    ImGui::Dummy(ImVec2(w, h + 2.0f));

    const float bw = (ImGui::GetContentRegionAvail().x - 8.0f) * 0.5f;
    if (ImGui::Button((lang != "en") ? "CENTRA VOLANTE (ZERO HW 0°)" : "SET HW CENTER (0°)", ImVec2(bw, 26.0f))) {
        const bool hw_ok = router.write_pxn_hardware_center();
        sw_offset_deg_ = hw_ok ? 0.0f : raw_deg;
        save_to_config(cfg, cfg_path);
        status_msg_ = hw_ok ? "[OK] Zero hardware 0.0° scritto su flash PXN VD10!" : "[OK] Offset software 0.0° salvato!";
    }
    ImGui::SameLine();
    if (ImGui::Button((lang != "en") ? "AUTO-CENTRA CON MOTORE FFB" : "AUTO-CENTER FFB", ImVec2(bw, 26.0f))) {
        start_ffb_autocenter();
    }

    ImGui::AlignTextToFramePadding();
    ImGui::Text("Trim Fine:");
    ImGui::SameLine();
    if (ImGui::Button("-0.5°")) { sw_offset_deg_ = std::clamp(sw_offset_deg_ - 0.5f, -25.0f, 25.0f); save_to_config(cfg, cfg_path); }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("-0.1°")) { sw_offset_deg_ = std::clamp(sw_offset_deg_ - 0.1f, -25.0f, 25.0f); save_to_config(cfg, cfg_path); }
    ImGui::SameLine(0.0f, 6.0f);
    ImGui::SetNextItemWidth(160.0f);
    if (ImGui::SliderFloat("##TrimSlider", &sw_offset_deg_, -15.0f, 15.0f, "%+.1f°")) {
        save_to_config(cfg, cfg_path);
    }
    ImGui::SameLine(0.0f, 6.0f);
    if (ImGui::Button("+0.1°")) { sw_offset_deg_ = std::clamp(sw_offset_deg_ + 0.1f, -25.0f, 25.0f); save_to_config(cfg, cfg_path); }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("+0.5°")) { sw_offset_deg_ = std::clamp(sw_offset_deg_ + 0.5f, -25.0f, 25.0f); save_to_config(cfg, cfg_path); }
    ImGui::SameLine(0.0f, 6.0f);
    if (ImGui::Button("Reset 0°")) {
        sw_offset_deg_ = 0.0f;
        save_to_config(cfg, cfg_path);
        status_msg_ = "[OK] Offset Trim azzerato a 0.0°";
    }

    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "PROFILI RAPIDI AUTO");
    struct CarPreset { const char* name; int angle; int torque; };
    const std::array<CarPreset, 4> car_presets{{
        {"FORMULA (360°)", 360, 85},
        {"GT3 / LMP (540°)", 540, 100},
        {"RALLY (720°)", 720, 90},
        {"STRADALE (900°)", 900, 75}
    }};
    const float cpw = std::floor((ImGui::GetContentRegionAvail().x - 3.0f * 6.0f) / 4.0f);
    for (std::size_t i = 0; i < car_presets.size(); ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 6.0f);
        const bool active = (hw_angle_deg_ == car_presets[i].angle && hw_torque_pct_ == car_presets[i].torque);
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.10f, 0.58f, 0.42f, 1.0f));
        if (ImGui::Button(car_presets[i].name, ImVec2(cpw, 25.0f))) {
            hw_angle_deg_ = car_presets[i].angle;
            hw_torque_pct_ = car_presets[i].torque;
            (void)router.write_pxn_hardware_angle(hw_angle_deg_, hw_torque_pct_);
            save_to_config(cfg, cfg_path);
            status_msg_ = std::string("[OK] Profilo ") + car_presets[i].name + " applicato!";
        }
        if (active) ImGui::PopStyleColor();
    }

    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.52f);
    if (ImGui::SliderInt("##TorqueCap", &hw_torque_pct_, 10, 100, "Forza FFB: %d%%")) {
        (void)router.write_pxn_hardware_angle(hw_angle_deg_, hw_torque_pct_);
        save_to_config(cfg, cfg_path);
    }
    ImGui::SameLine();
    if (ImGui::Checkbox("Soft-Lock", &soft_lock_enabled_)) {
        save_to_config(cfg, cfg_path);
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    if (ImGui::SliderInt("##SLStr", &soft_lock_strength_, 20, 100, "Blocco: %d%%")) {
        save_to_config(cfg, cfg_path);
    }

    const std::array<int, 6> presets{360, 480, 540, 720, 900, 1080};
    const float pw = std::floor((ImGui::GetContentRegionAvail().x - 5.0f * 5.0f) / 6.0f);
    for (std::size_t i = 0; i < presets.size(); ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 5.0f);
        char lbl[16];
        std::snprintf(lbl, sizeof(lbl), "%d°", presets[i]);
        const bool is_sel = (hw_angle_deg_ == presets[i]);
        if (is_sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.55f, 0.85f, 1.0f));
        if (ImGui::Button(lbl, ImVec2(pw, 23.0f))) {
            hw_angle_deg_ = presets[i];
            (void)router.write_pxn_hardware_angle(hw_angle_deg_, hw_torque_pct_);
            save_to_config(cfg, cfg_path);
            status_msg_ = "[OK] Fine-corsa motore: " + std::to_string(hw_angle_deg_) + "°";
        }
        if (is_sel) ImGui::PopStyleColor();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "CALIBRAZIONE PEDALI: %s", pedals_name_.c_str());

    if (pedals_fd_ < 0) {
        ImGui::TextDisabled("Nessuna pedaliera USB rilevata su /dev/input/by-id.");
    } else {
        const char* p_names[3] = {"FRENO", "FRIZ.", "GAS"};
        const ImVec4 p_cols[3] = {
            ImVec4(0.92f, 0.25f, 0.25f, 1.0f),
            ImVec4(0.25f, 0.65f, 0.95f, 1.0f),
            ImVec4(0.20f, 0.85f, 0.40f, 1.0f)
        };

        for (std::size_t i = 0; i < 3; ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (pedals_[i].code < 0) {
                ImGui::TextDisabled("%s: asse non presente", p_names[i]);
                ImGui::PopID();
                continue;
            }
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%-5s", p_names[i]);
            ImGui::SameLine(56.0f);

            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, p_cols[i]);
            char ovl[24];
            std::snprintf(ovl, sizeof(ovl), "%.0f%%", static_cast<double>(pedals_[i].norm * 100.0f));
            ImGui::ProgressBar(pedals_[i].norm, ImVec2(140.0f, 20.0f), ovl);
            ImGui::PopStyleColor();

            ImGui::SameLine();
            if (ImGui::Button("Set 0%")) {
                pedals_[i].cal_min = pedals_[i].raw;
                if (pedals_[i].cal_max <= pedals_[i].cal_min) pedals_[i].cal_max = pedals_[i].cal_min + 1;
                save_to_config(cfg, cfg_path);
                status_msg_ = std::string("[OK] Punto riposo (0%) salvato per ") + p_names[i];
            }
            ImGui::SameLine(0.0f, 4.0f);
            if (ImGui::Button("Set 100%")) {
                pedals_[i].cal_max = pedals_[i].raw;
                if (pedals_[i].cal_max <= pedals_[i].cal_min) pedals_[i].cal_min = pedals_[i].cal_max - 1;
                save_to_config(cfg, cfg_path);
                status_msg_ = std::string("[OK] Fondo corsa (100%) salvato per ") + p_names[i];
            }
            ImGui::SameLine(0.0f, 6.0f);
            float dz_pct = pedals_[i].dz_low * 100.0f;
            ImGui::SetNextItemWidth(105.0f);
            if (ImGui::SliderFloat("##DZ", &dz_pct, 0.0f, 20.0f, "DZ: %.0f%%")) {
                pedals_[i].dz_low = dz_pct / 100.0f;
                save_to_config(cfg, cfg_path);
            }
            ImGui::SameLine(0.0f, 4.0f);
            if (ImGui::Button("Reset")) {
                pedals_[i].cal_min = pedals_[i].hw_min;
                pedals_[i].cal_max = pedals_[i].hw_max;
                pedals_[i].dz_low = 0.02f;
                pedals_[i].dz_high = 0.01f;
                save_to_config(cfg, cfg_path);
                status_msg_ = std::string("[OK] Calibrazione ") + p_names[i] + " ripristinata";
            }
            ImGui::PopID();
        }
    }

    ImGui::Spacing();
    if (ImGui::Button((lang != "en") ? "TEST LED VOLANTE (BIANCO + RPM)" : "TEST WHEEL LEDS", ImVec2(-1, 24.0f))) {
        DashState test_st{};
        test_st.rpm = 8200; test_st.max_rpm = 8500;
        router.maintain_wheel_link(test_st, true);
        status_msg_ = "[OK] Impulso LED inviato al volante!";
    }

    if (!status_msg_.empty()) {
        ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.55f, 1.0f), "%s", status_msg_.c_str());
    }
}

} // namespace osw
