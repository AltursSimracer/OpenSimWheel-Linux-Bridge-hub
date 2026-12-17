#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace telemetry::ui {

enum class Language : uint8_t {
    IT = 0,
    EN = 1,
    DE = 2,
    FR = 3,
    ES = 4
};

struct UiStrings {
    std::string_view lang_code;
    std::string_view lang_label;
    std::string_view app_title;
    std::string_view app_subtitle;
    std::string_view notice_box;
    std::string_view lbl_language;
    std::string_view lbl_lan_ip;
    std::string_view lbl_wifi_ip;
    std::string_view lbl_not_connected;
    std::string_view lbl_disp_ip;
    std::string_view lbl_disp_port;
    std::string_view lbl_game_port;
    std::string_view lbl_shift_pct;
    std::string_view btn_start;
    std::string_view btn_exit;
    std::string_view btn_stop_hub;
    std::string_view btn_demo_on;
    std::string_view btn_demo_off;
    std::string_view btn_shm_help;
    std::string_view shm_popup_title;
    std::string_view shm_popup_body;
    std::string_view shm_popup_dont_show;
    std::string_view kernel_section;
    std::string_view kernel_status_locked;
    std::string_view kernel_status_unlocked;
    std::string_view kernel_btn_unlock;
    std::string_view kernel_btn_restore;
    std::string_view kernel_hint;
    std::string_view status_active_title;
    std::string_view status_wheel_ok;
    std::string_view status_wheel_wait;
    std::string_view qr_title;
    std::string_view qr_hint;
};

[[nodiscard]] Language language_from_code(std::string_view code) noexcept;
[[nodiscard]] const UiStrings& get_ui_strings(Language lang) noexcept;
[[nodiscard]] constexpr std::array<std::string_view, 5> language_dropdown_labels() noexcept {
    return {"IT - Italiano", "EN - English", "DE - Deutsch", "FR - Francais", "ES - Espanol"};
}

} // namespace telemetry::ui
