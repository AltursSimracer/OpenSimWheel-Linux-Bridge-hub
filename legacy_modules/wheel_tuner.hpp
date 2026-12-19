#pragma once
#include "osw/output_router.hpp"
#include "osw/ini_config.hpp"
#include <array>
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
    float norm{0.0f};
};

class WheelTuner {
public:
    WheelTuner() = default;
    ~WheelTuner();

    WheelTuner(const WheelTuner&) = delete;
    WheelTuner& operator=(const WheelTuner&) = delete;

    void load_from_config(const IniConfig& cfg);
    void save_to_config(IniConfig& cfg, const std::string& cfg_path) const;
    void render_imgui_panel(MultiProtocolRouter& router, IniConfig& cfg, const std::string& cfg_path, std::string_view lang);

private:
    void ensure_evdev_open();
    void ensure_pedals_open();
    void close_evdev() noexcept;
    void poll_evdev();
    void poll_pedals();
    void start_ffb_autocenter();
    void update_ffb_autocenter(MultiProtocolRouter& router, IniConfig& cfg, const std::string& cfg_path);
    void update_soft_lock(float live_deg);

    int evdev_fd_{-1};
    std::string evdev_name_{"Nessun volante rilevato"};
    int abs_min_{-32768};
    int abs_max_{32767};
    int raw_x_{0};
    float steer_norm_{0.0f};
    float sw_offset_deg_{0.0f};

    int pedals_fd_{-1};
    std::string pedals_name_{"Nessuna pedaliera rilevata"};
    std::array<PedalCalib, 3> pedals_{};

    int hw_angle_deg_{540};
    int hw_torque_pct_{100};
    bool soft_lock_enabled_{true};
    int soft_lock_strength_{80};
    int soft_lock_id_{-1};
    bool soft_lock_active_{false};

    int led_start_pct_{40};
    int led_shift_pct_{94};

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
