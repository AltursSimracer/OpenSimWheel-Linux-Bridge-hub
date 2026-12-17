#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace telemetry::ui {

class QrMatrix {
public:
    [[nodiscard]] static QrMatrix encode(std::string_view text);

    [[nodiscard]] int size() const noexcept { return size_; }
    [[nodiscard]] bool module_at(int x, int y) const noexcept;

private:
    int size_{0};
    std::vector<uint8_t> modules_;
};

[[nodiscard]] std::string detect_local_lan_ip();
[[nodiscard]] std::string detect_wired_lan_ip();
[[nodiscard]] std::string detect_wifi_wlan_ip();

} // namespace telemetry::ui
