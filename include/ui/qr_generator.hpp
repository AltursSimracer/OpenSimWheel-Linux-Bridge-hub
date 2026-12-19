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
