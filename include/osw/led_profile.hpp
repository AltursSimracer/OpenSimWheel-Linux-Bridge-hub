#pragma once

#include "osw/dash_state.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace osw {

inline constexpr std::size_t MAX_WHEEL_LEDS = 24;

struct RgbColor {
    uint8_t r{0};
    uint8_t g{0};
    uint8_t b{0};

    [[nodiscard]] constexpr bool operator==(const RgbColor&) const noexcept = default;
};

enum class LedDirection : uint8_t {
    LeftToRight = 0,
    CenterOut   = 1,
    EdgesIn     = 2
};

enum class FlagOverrideMode : uint8_t {
    Disabled    = 0,
    FullBar     = 1,
    OuterEdges  = 2
};

struct SingleLedRule {
    float trigger_rpm_pct{75.0f};
    RgbColor color{0, 255, 0};
};

struct LedProfile {
    std::string name{"Default GT/Formula"};
    uint8_t led_count{16};
    uint8_t brightness_pct{80};
    LedDirection direction{LedDirection::LeftToRight};

    float limiter_rpm_pct{97.5f};
    float limiter_blink_hz{12.0f};
    RgbColor limiter_color{255, 0, 0};
    bool limiter_alternate{false};

    bool enable_pit_limiter{true};
    float pit_blink_hz{4.0f};
    RgbColor pit_color_a{0, 120, 255};
    RgbColor pit_color_b{255, 255, 255};

    FlagOverrideMode flag_mode{FlagOverrideMode::OuterEdges};
    uint8_t edge_led_count{2};
    bool enable_spotter{true};
    RgbColor spotter_color{255, 60, 0};

    bool enable_drs_led{true};
    RgbColor drs_color{0, 255, 180};
    bool enable_tc_abs_flash{false};
    RgbColor tc_color{255, 180, 0};
    RgbColor abs_color{180, 0, 255};

    // Retroilluminazione 18 Tasti PXN GT-One
    RgbColor btn_color{255, 255, 255};
    uint8_t btn_brightness_pct{80};
    bool btn_react_flags{true};

    std::array<SingleLedRule, MAX_WHEEL_LEDS> leds{};

    LedProfile();
    void apply_preset_gt();
    void apply_preset_f1();
    void apply_preset_rally();
};

struct LedFrameOutput {
    uint8_t active_count{16};
    uint16_t led_bits{0};
    bool limiter_active{false};
    std::array<RgbColor, MAX_WHEEL_LEDS> colors{};
    RgbColor active_btn_color{200, 200, 200};
};

class LedEngine {
public:
    LedEngine() = default;

    void set_profile(const LedProfile& profile) noexcept { profile_ = profile; }
    [[nodiscard]] const LedProfile& profile() const noexcept { return profile_; }
    [[nodiscard]] LedProfile& profile_mut() noexcept { return profile_; }

    [[nodiscard]] LedFrameOutput evaluate(const DashState& state, double now_sec) const noexcept;

    [[nodiscard]] static bool save_profile(const LedProfile& profile, std::string_view filepath);
    [[nodiscard]] static bool load_profile(LedProfile& out_profile, std::string_view filepath);

private:
    [[nodiscard]] RgbColor apply_brightness(RgbColor c) const noexcept;
    [[nodiscard]] std::size_t map_logical_to_physical(std::size_t logical_idx, std::size_t count) const noexcept;

    LedProfile profile_{};
};

} // namespace osw
