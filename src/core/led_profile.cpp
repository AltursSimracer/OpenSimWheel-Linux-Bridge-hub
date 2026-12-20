#include "osw/led_profile.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>

namespace osw {

namespace {

[[nodiscard]] constexpr uint8_t clamp_u8(int val) noexcept {
    if (val < 0) return 0;
    if (val > 255) return 255;
    return static_cast<uint8_t>(val);
}

[[nodiscard]] constexpr float clamp_pct(float val) noexcept {
    if (val < 0.0f) return 0.0f;
    if (val > 100.0f) return 100.0f;
    return val;
}

[[nodiscard]] std::string_view trim_sv(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return sv;
}

[[nodiscard]] std::string color_to_hex(RgbColor c) {
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "#%02X%02X%02X",
                  static_cast<unsigned int>(c.r),
                  static_cast<unsigned int>(c.g),
                  static_cast<unsigned int>(c.b));
    return std::string{buf};
}

[[nodiscard]] RgbColor hex_to_color(std::string_view sv, RgbColor fallback) noexcept {
    sv = trim_sv(sv);
    if (!sv.empty() && sv.front() == '#') {
        sv.remove_prefix(1);
    }
    if (sv.size() != 6) {
        return fallback;
    }
    unsigned int rgb_val = 0;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), rgb_val, 16);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
        return fallback;
    }
    return RgbColor{
        static_cast<uint8_t>((rgb_val >> 16U) & 0xFFU),
        static_cast<uint8_t>((rgb_val >> 8U) & 0xFFU),
        static_cast<uint8_t>(rgb_val & 0xFFU)
    };
}

[[nodiscard]] int parse_int(std::string_view sv, int fallback) noexcept {
    sv = trim_sv(sv);
    int out = fallback;
    const auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
    return (ec == std::errc{}) ? out : fallback;
}

[[nodiscard]] float parse_float(std::string_view sv, float fallback) noexcept {
    sv = trim_sv(sv);
    if (sv.empty()) return fallback;
    try {
        return std::stof(std::string{sv});
    } catch (...) {
        return fallback;
    }
}

} // namespace

LedProfile::LedProfile() {
    apply_preset_gt();
}

void LedProfile::apply_preset_gt() {
    name = "GT3 / Endurance (16 LED)";
    led_count = 16;
    direction = LedDirection::LeftToRight;
    limiter_rpm_pct = 97.5f;
    limiter_blink_hz = 12.0f;
    limiter_color = RgbColor{255, 0, 0};
    limiter_alternate = false;

    for (std::size_t i = 0; i < MAX_WHEEL_LEDS; ++i) {
        const float ratio = static_cast<float>(i) / 15.0f;
        const float pct = 75.0f + ratio * 22.0f;
        RgbColor col{0, 255, 0};
        if (i >= 6 && i < 11) {
            col = RgbColor{255, 200, 0};
        } else if (i >= 11) {
            col = RgbColor{255, 0, 0};
        }
        leds[i] = SingleLedRule{pct, col};
    }
}


void LedProfile::apply_preset_f1() {
    name = "Formula / Open Wheel (15 LED)";
    led_count = 15;
    direction = LedDirection::LeftToRight;
    limiter_rpm_pct = 98.0f;
    limiter_blink_hz = 14.0f;
    limiter_color = RgbColor{0, 140, 255};
    limiter_alternate = false;
    for (std::size_t i = 0; i < MAX_WHEEL_LEDS; ++i) {
        const float pct = 78.0f + (static_cast<float>(i) / 14.0f) * 19.5f;
        RgbColor col{0, 255, 40};
        if (i >= 5 && i < 10) col = RgbColor{255, 20, 20};
        else if (i >= 10) col = RgbColor{0, 120, 255};
        leds[i] = SingleLedRule{pct, col};
    }
}

void LedProfile::apply_preset_rally() {
    name = "Rally / Touring (12 LED Center-Out)";
    led_count = 12;
    direction = LedDirection::CenterOut;
    limiter_rpm_pct = 96.5f;
    limiter_blink_hz = 10.0f;
    limiter_color = RgbColor{255, 255, 255};
    limiter_alternate = true;
    for (std::size_t i = 0; i < MAX_WHEEL_LEDS; ++i) {
        const float pct = 70.0f + (static_cast<float>(i) / 11.0f) * 26.0f;
        RgbColor col{0, 220, 80};
        if (i >= 4 && i < 8) col = RgbColor{255, 140, 0};
        else if (i >= 8) col = RgbColor{255, 0, 40};
        leds[i] = SingleLedRule{pct, col};
    }
}

RgbColor LedEngine::apply_brightness(RgbColor c) const noexcept {
    const float scale = clamp_pct(static_cast<float>(profile_.brightness_pct)) / 100.0f;
    return RgbColor{
        clamp_u8(static_cast<int>(std::lround(static_cast<float>(c.r) * scale))),
        clamp_u8(static_cast<int>(std::lround(static_cast<float>(c.g) * scale))),
        clamp_u8(static_cast<int>(std::lround(static_cast<float>(c.b) * scale)))
    };
}

std::size_t LedEngine::map_logical_to_physical(std::size_t logical_idx, std::size_t count) const noexcept {
    if (count <= 1 || logical_idx >= count) return logical_idx;
    switch (profile_.direction) {
        case LedDirection::LeftToRight: return logical_idx;
        case LedDirection::CenterOut: {
            const std::size_t mid_left = (count - 1) / 2;
            const std::size_t step = (logical_idx + 1) / 2;
            if ((logical_idx % 2) == 0) return (mid_left >= step) ? (mid_left - step) : 0;
            const std::size_t right_idx = mid_left + step;
            return (right_idx < count) ? right_idx : (count - 1);
        }
        case LedDirection::EdgesIn: {
            const std::size_t step = logical_idx / 2;
            if ((logical_idx % 2) == 0) return step;
            return (count - 1 >= step) ? (count - 1 - step) : 0;
        }
    }
    return logical_idx;
}

LedFrameOutput LedEngine::evaluate(const DashState& state, double now_sec) const noexcept {
    LedFrameOutput out{};
    const std::size_t count = std::clamp<std::size_t>(profile_.led_count, 1, MAX_WHEEL_LEDS);
    out.active_count = static_cast<uint8_t>(count);

    float rpm_pct = (state.max_rpm > 0 && state.rpm > 0)
        ? (static_cast<float>(state.rpm) / static_cast<float>(state.max_rpm)) * 100.0f
        : static_cast<float>(std::max(0, state.led_pct));

    const bool hit_limiter = (rpm_pct >= profile_.limiter_rpm_pct) && (state.rpm > 500);
    out.limiter_active = hit_limiter;

    if (hit_limiter) {
        const double period = (profile_.limiter_blink_hz > 0.1f) ? (1.0 / static_cast<double>(profile_.limiter_blink_hz)) : 0.1;
        const bool phase_on = std::fmod(now_sec, period) < (period * 0.5);
        for (std::size_t i = 0; i < count; ++i) {
            if (profile_.limiter_alternate) {
                if ((phase_on && (i % 2) == 0) || (!phase_on && (i % 2) != 0)) out.colors[i] = apply_brightness(profile_.limiter_color);
            } else if (phase_on) {
                out.colors[i] = apply_brightness(profile_.limiter_color);
            }
        }
    } else {
        for (std::size_t logical = 0; logical < count; ++logical) {
            if (rpm_pct >= profile_.leds[logical].trigger_rpm_pct) {
                const std::size_t phys = map_logical_to_physical(logical, count);
                if (phys < count) out.colors[phys] = apply_brightness(profile_.leds[logical].color);
            }
        }
    }

    if (profile_.enable_pit_limiter && state.in_pit) {
        const double period = (profile_.pit_blink_hz > 0.1f) ? (1.0 / static_cast<double>(profile_.pit_blink_hz)) : 0.25;
        const bool phase_a = std::fmod(now_sec, period) < (period * 0.5);
        for (std::size_t i = 0; i < count; ++i) {
            out.colors[i] = apply_brightness(((phase_a && (i % 2) == 0) || (!phase_a && (i % 2) != 0)) ? profile_.pit_color_a : profile_.pit_color_b);
        }
    }

    if (profile_.enable_drs_led && state.drs > 0 && !state.in_pit && !hit_limiter) {
        const std::size_t mid = count / 2;
        out.colors[mid] = apply_brightness(profile_.drs_color);
        if (count >= 4 && mid > 0) out.colors[mid - 1] = apply_brightness(profile_.drs_color);
    }

    if (profile_.enable_tc_abs_flash && !state.in_pit && (std::fmod(now_sec, 0.08) < 0.04) && (state.tc > 0 || state.abs > 0)) {
        const RgbColor c = (state.abs > 0) ? profile_.abs_color : profile_.tc_color;
        out.colors[0] = apply_brightness(c);
        out.colors[count - 1] = apply_brightness(c);
    }

    if (profile_.flag_mode != FlagOverrideMode::Disabled && state.flag != "none" && !state.flag.empty()) {
        RgbColor flag_col{0, 0, 0};
        bool has_flag = true;
        if (state.flag == "yellow") flag_col = RgbColor{255, 210, 0};
        else if (state.flag == "blue") flag_col = RgbColor{0, 100, 255};
        else if (state.flag == "red") flag_col = RgbColor{255, 0, 0};
        else if (state.flag == "white") flag_col = RgbColor{255, 255, 255};
        else if (state.flag == "green") flag_col = RgbColor{0, 255, 50};
        else has_flag = false;

        if (has_flag) {
            const RgbColor applied = (std::fmod(now_sec, 0.30) < 0.18) ? apply_brightness(flag_col) : RgbColor{0, 0, 0};
            if (profile_.flag_mode == FlagOverrideMode::FullBar) {
                for (std::size_t i = 0; i < count; ++i) out.colors[i] = applied;
            } else {
                const std::size_t edges = std::min<std::size_t>(profile_.edge_led_count, count / 2);
                for (std::size_t i = 0; i < edges; ++i) {
                    out.colors[i] = applied;
                    out.colors[count - 1 - i] = applied;
                }
            }
        }
    }

    if (profile_.enable_spotter && count >= 2) {
        const std::size_t edges = std::min<std::size_t>(profile_.edge_led_count, count / 2);
        const RgbColor spot_col = apply_brightness(profile_.spotter_color);
        if (state.spotter_left > 0) for (std::size_t i = 0; i < edges; ++i) out.colors[i] = spot_col;
        if (state.spotter_right > 0) for (std::size_t i = 0; i < edges; ++i) out.colors[count - 1 - i] = spot_col;
    }

    uint16_t bits = 0;
    const std::size_t max_bits = std::min<std::size_t>(count, 16);
    for (std::size_t i = 0; i < max_bits; ++i) {
        if (out.colors[i].r > 0 || out.colors[i].g > 0 || out.colors[i].b > 0) bits |= static_cast<uint16_t>(1U << i);
    }
    // Calcolo colore tasti PXN GT-One
    RgbColor raw_btn = profile_.btn_color;
    if (profile_.btn_react_flags) {
        if (profile_.enable_pit_limiter && state.in_pit) {
            const bool phase_a = std::fmod(now_sec, 0.25) < 0.125;
            raw_btn = phase_a ? profile_.pit_color_a : profile_.pit_color_b;
        } else if (state.flag == "yellow") {
            raw_btn = RgbColor{255, 160, 0};
        } else if (state.flag == "red" || state.flag == "black") {
            raw_btn = RgbColor{255, 0, 0};
        } else if (state.flag == "blue") {
            raw_btn = RgbColor{0, 100, 255};
        }
    }
    const float btn_scale = clamp_pct(static_cast<float>(profile_.btn_brightness_pct)) / 100.0f;
    out.active_btn_color = RgbColor{
        clamp_u8(static_cast<int>(std::lround(static_cast<float>(raw_btn.r) * btn_scale))),
        clamp_u8(static_cast<int>(std::lround(static_cast<float>(raw_btn.g) * btn_scale))),
        clamp_u8(static_cast<int>(std::lround(static_cast<float>(raw_btn.b) * btn_scale)))
    };

    out.led_bits = bits;
    return out;
}

bool LedEngine::save_profile(const LedProfile& p, std::string_view filepath) {
    std::ofstream ofs{std::string{filepath}, std::ios::trunc};
    if (!ofs.is_open()) return false;
    ofs << "[General]\nname=" << p.name << "\nled_count=" << static_cast<int>(p.led_count)
        << "\nbrightness_pct=" << static_cast<int>(p.brightness_pct) << "\ndirection=" << static_cast<int>(p.direction) << "\n\n"
        << "[Limiter]\nlimiter_rpm_pct=" << p.limiter_rpm_pct << "\nlimiter_blink_hz=" << p.limiter_blink_hz
        << "\nlimiter_color=" << color_to_hex(p.limiter_color) << "\nlimiter_alternate=" << (p.limiter_alternate ? 1 : 0) << "\n\n"
        << "[Alerts]\nenable_pit_limiter=" << (p.enable_pit_limiter ? 1 : 0) << "\npit_blink_hz=" << p.pit_blink_hz
        << "\npit_color_a=" << color_to_hex(p.pit_color_a) << "\npit_color_b=" << color_to_hex(p.pit_color_b)
        << "\nflag_mode=" << static_cast<int>(p.flag_mode) << "\nedge_led_count=" << static_cast<int>(p.edge_led_count)
        << "\nenable_spotter=" << (p.enable_spotter ? 1 : 0) << "\nspotter_color=" << color_to_hex(p.spotter_color)
        << "\nenable_drs_led=" << (p.enable_drs_led ? 1 : 0) << "\ndrs_color=" << color_to_hex(p.drs_color)
        << "\nenable_tc_abs_flash=" << (p.enable_tc_abs_flash ? 1 : 0) << "\ntc_color=" << color_to_hex(p.tc_color)
        << "\nabs_color=" << color_to_hex(p.abs_color) << "\nbtn_color=" << color_to_hex(p.btn_color) << "\nbtn_brightness_pct=" << static_cast<int>(p.btn_brightness_pct) << "\nbtn_react_flags=" << (p.btn_react_flags ? 1 : 0) << "\n\n[Leds]\n";
    for (std::size_t i = 0; i < MAX_WHEEL_LEDS; ++i) {
        ofs << "led_" << i << "_pct=" << p.leds[i].trigger_rpm_pct << "\nled_" << i << "_color=" << color_to_hex(p.leds[i].color) << "\n";
    }
    return ofs.good();
}

bool LedEngine::load_profile(LedProfile& out, std::string_view filepath) {
    std::ifstream ifs{std::string{filepath}};
    if (!ifs.is_open()) return false;

    std::string line;
    while (std::getline(ifs, line)) {
        const std::string_view sv = trim_sv(line);
        if (sv.empty() || sv.front() == '#' || sv.front() == ';' || sv.front() == '[') continue;
        const std::size_t eq = sv.find('=');
        if (eq == std::string_view::npos) continue;

        const std::string_view key = trim_sv(sv.substr(0, eq));
        const std::string_view val = trim_sv(sv.substr(eq + 1));

        if (key == "name") out.name = std::string{val};
        else if (key == "led_count") out.led_count = static_cast<uint8_t>(std::clamp(parse_int(val, 16), 1, 24));
        else if (key == "brightness_pct") out.brightness_pct = static_cast<uint8_t>(std::clamp(parse_int(val, 80), 0, 100));
        else if (key == "direction") out.direction = static_cast<LedDirection>(std::clamp(parse_int(val, 0), 0, 2));
        else if (key == "limiter_rpm_pct") out.limiter_rpm_pct = clamp_pct(parse_float(val, 97.5f));
        else if (key == "limiter_blink_hz") out.limiter_blink_hz = std::clamp(parse_float(val, 12.0f), 1.0f, 30.0f);
        else if (key == "limiter_color") out.limiter_color = hex_to_color(val, out.limiter_color);
        else if (key == "limiter_alternate") out.limiter_alternate = (parse_int(val, 0) != 0);
        else if (key == "enable_pit_limiter") out.enable_pit_limiter = (parse_int(val, 1) != 0);
        else if (key == "pit_blink_hz") out.pit_blink_hz = std::clamp(parse_float(val, 4.0f), 1.0f, 20.0f);
        else if (key == "pit_color_a") out.pit_color_a = hex_to_color(val, out.pit_color_a);
        else if (key == "pit_color_b") out.pit_color_b = hex_to_color(val, out.pit_color_b);
        else if (key == "flag_mode") out.flag_mode = static_cast<FlagOverrideMode>(std::clamp(parse_int(val, 2), 0, 2));
        else if (key == "edge_led_count") out.edge_led_count = static_cast<uint8_t>(std::clamp(parse_int(val, 2), 1, 8));
        else if (key == "enable_spotter") out.enable_spotter = (parse_int(val, 1) != 0);
        else if (key == "spotter_color") out.spotter_color = hex_to_color(val, out.spotter_color);
        else if (key == "enable_drs_led") out.enable_drs_led = (parse_int(val, 1) != 0);
        else if (key == "drs_color") out.drs_color = hex_to_color(val, out.drs_color);
        else if (key == "enable_tc_abs_flash") out.enable_tc_abs_flash = (parse_int(val, 0) != 0);
        else if (key == "tc_color") out.tc_color = hex_to_color(val, out.tc_color);
        else if (key == "abs_color") out.abs_color = hex_to_color(val, out.abs_color);
        else if (key == "btn_color") out.btn_color = hex_to_color(val, out.btn_color);
        else if (key == "btn_brightness_pct") out.btn_brightness_pct = static_cast<uint8_t>(std::clamp(parse_int(val, 80), 0, 100));
        else if (key == "btn_react_flags") out.btn_react_flags = (parse_int(val, 1) != 0);
        else if (key.starts_with("led_")) {
            const std::string_view rest = key.substr(4);
            const std::size_t underscore = rest.find('_');
            if (underscore != std::string_view::npos) {
                const int idx = parse_int(rest.substr(0, underscore), -1);
                const std::string_view prop = rest.substr(underscore + 1);
                if (idx >= 0 && idx < static_cast<int>(MAX_WHEEL_LEDS)) {
                    const auto u_idx = static_cast<std::size_t>(idx);
                    if (prop == "pct") out.leds[u_idx].trigger_rpm_pct = clamp_pct(parse_float(val, 75.0f));
                    else if (prop == "color") out.leds[u_idx].color = hex_to_color(val, out.leds[u_idx].color);
                }
            }
        }
    }
    return true;
}

} // namespace osw
