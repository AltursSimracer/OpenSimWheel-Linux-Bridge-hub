#pragma once
#include "osw/output_router.hpp"
#include "osw/ini_config.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>

namespace osw {

struct PedalCalib {
    int code{-1};
    int hw_min{0};
    int hw_max{65535};
    int raw{0};
    int cal_min{0};
    int cal_max{65535};
    float dz_low{0.02f};
    float dz_high{0.01f};
    float gamma{1.0f};
    float norm{0.0f};

    [[nodiscard]] float compute_norm() const noexcept {
        if (code < 0) return 0.0f;
        const float span = std::max(1.0f, static_cast<float>(cal_max - cal_min));
        float pct = std::clamp(static_cast<float>(raw - cal_min) / span, 0.0f, 1.0f);
        const float dlo = std::clamp(dz_low, 0.0f, 0.45f);
        const float dhi = std::clamp(dz_high, 0.0f, 0.45f);
        const float usable = std::max(0.05f, 1.0f - dlo - dhi);
        pct = std::clamp((pct - dlo) / usable, 0.0f, 1.0f);
        const float g = std::clamp(gamma, 0.40f, 3.00f);
        return std::pow(pct, g);
    }
};

class WheelTuner {
public:
    WheelTuner() = default;
    ~WheelTuner();

    WheelTuner(const WheelTuner&) = delete;
    WheelTuner& operator=(const WheelTuner&) = delete;

    void load_from_config(const IniConfig& cfg);
    void save_to_config(IniConfig& cfg, const std::string& cfg_path) const;

    void tick(MultiProtocolRouter& router, IniConfig& cfg, const std::string& cfg_path);
    void start_ffb_autocenter();
    void pulse_ffb_test();
    void rescan_devices();

    [[nodiscard]] bool is_wheel_connected() const noexcept { return evdev_fd_ >= 0; }
    [[nodiscard]] bool is_pedals_connected() const noexcept { return pedals_fd_ >= 0; }
    [[nodiscard]] const std::string& wheel_name() const noexcept { return evdev_name_; }
    [[nodiscard]] const std::string& pedals_name() const noexcept { return pedals_name_; }
    [[nodiscard]] const std::string& status_message() const noexcept { return status_msg_; }

    [[nodiscard]] float steer_norm() const noexcept { return steer_norm_; }
    [[nodiscard]] float raw_deg() const noexcept { return steer_norm_ * (static_cast<float>(hw_angle_deg) * 0.5f); }
    [[nodiscard]] float live_deg() const noexcept { return raw_deg() - sw_offset_deg; }
    [[nodiscard]] bool is_autocenter_running() const noexcept { return ac_running_; }
    [[nodiscard]] bool is_soft_lock_active() const noexcept { return soft_lock_active_; }

    [[nodiscard]] static int16_t compute_soft_lock_level(float cur_live_deg, int angle_deg, int strength_pct) noexcept {
        const float half_lock = static_cast<float>(angle_deg) * 0.5f;
        const float over = std::abs(cur_live_deg) - half_lock;
        if (over <= 0.0f || strength_pct <= 0) return 0;
        const float ramp = std::clamp(over / 15.0f, 0.0f, 1.0f);
        const float str = std::clamp(static_cast<float>(strength_pct) / 100.0f, 0.0f, 1.0f);
        const int mag = static_cast<int>(std::lround(ramp * str * 32000.0f));
        return static_cast<int16_t>(std::clamp(mag, 0, 32767));
    }

    int hw_angle_deg{540};
    int hw_torque_pct{100};
    float sw_offset_deg{0.0f};
    bool soft_lock_enabled{true};
    int soft_lock_strength{80};
    bool auto_center_on_start{true};
    bool idle_spring_enabled{false};
    int idle_spring_strength{35};
    int led_start_pct{40};
    int led_shift_pct{94};
    std::array<PedalCalib, 3> pedals{};

private:
    [[nodiscard]] static double now_sec() noexcept;
    void update_steer_norm_from_raw() noexcept;
    void ensure_evdev_open();
    void ensure_pedals_open();
    void close_wheel_only() noexcept;
    void close_pedals_only() noexcept;
    void close_evdev() noexcept;
    void poll_evdev();
    void poll_pedals();
    void update_ffb_autocenter(MultiProtocolRouter& router, IniConfig& cfg, const std::string& cfg_path);
    void update_soft_lock(float cur_live_deg);
    void update_idle_spring(float cur_live_deg);

    int evdev_fd_{-1};
    std::string evdev_name_{"Nessun volante rilevato"};
    int abs_min_{-32768};
    int abs_max_{32767};
    int raw_x_{0};
    float steer_norm_{0.0f};

    int pedals_fd_{-1};
    std::string pedals_name_{"Nessuna pedaliera rilevata"};

    int soft_lock_id_{-1};
    bool soft_lock_active_{false};
    int test_pulse_id_{-1};

    int idle_spring_id_{-1};
    bool idle_spring_active_{false};
    bool startup_ac_done_{false};

    bool ac_running_{false};
    int ac_phase_{0};
    double ac_start_ts_{0.0};
    int ac_spring_id_{-1};
    int ac_damper_id_{-1};
    float ac_prev_deg_{0.0f};
    float ac_vel_filt_{0.0f};
    double ac_prev_ts_{0.0};
    double ac_centered_since_{0.0};

    std::string status_msg_;
};

} // namespace osw
