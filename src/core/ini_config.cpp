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

#include "core/ini_config.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>

namespace telemetry::core {

std::string IniConfig::trim(std::string_view sv) {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

std::string IniConfig::to_lower(std::string_view sv) {
    std::string out(sv);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

bool IniConfig::load(const std::string& filepath) {
    std::ifstream file(filepath);
    if (!file.is_open()) {
        return false;
    }

    std::string current_section = "DEFAULT";
    std::string line;

    while (std::getline(file, line)) {
        const std::string cleaned = trim(line);
        if (cleaned.empty() || cleaned.front() == ';' || cleaned.front() == '#') {
            continue;
        }

        if (cleaned.front() == '[' && cleaned.back() == ']' && cleaned.size() >= 3) {
            current_section = to_lower(trim(std::string_view(cleaned).substr(1, cleaned.size() - 2)));
            continue;
        }

        const auto eq_pos = cleaned.find('=');
        if (eq_pos == std::string::npos) {
            continue;
        }

        const std::string key = to_lower(trim(std::string_view(cleaned).substr(0, eq_pos)));
        const std::string val = trim(std::string_view(cleaned).substr(eq_pos + 1));
        if (!key.empty()) {
            data_[current_section][key] = val;
        }
    }

    return true;
}

bool IniConfig::save(const std::string& filepath) const {
    std::ofstream file(filepath, std::ios::trunc);
    if (!file.is_open()) {
        return false;
    }

    for (const auto& [section, entries] : data_) {
        file << "[" << section << "]\n";
        for (const auto& [key, val] : entries) {
            file << key << " = " << val << "\n";
        }
        file << "\n";
    }

    return file.good();
}

std::string IniConfig::get_string(std::string_view section, std::string_view key, std::string_view default_val) const {
    const auto sec_it = data_.find(to_lower(section));
    if (sec_it == data_.end()) {
        return std::string(default_val);
    }
    const auto key_it = sec_it->second.find(to_lower(key));
    if (key_it == sec_it->second.end() || key_it->second.empty()) {
        return std::string(default_val);
    }
    return key_it->second;
}

int IniConfig::get_int(std::string_view section, std::string_view key, int default_val) const {
    const std::string raw = get_string(section, key, "");
    if (raw.empty()) {
        return default_val;
    }
    int parsed = default_val;
    const auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), parsed);
    if (ec != std::errc{}) {
        return default_val;
    }
    return parsed;
}

bool IniConfig::get_bool(std::string_view section, std::string_view key, bool default_val) const {
    const std::string raw = to_lower(get_string(section, key, ""));
    if (raw.empty()) {
        return default_val;
    }
    if (raw == "true" || raw == "1" || raw == "yes" || raw == "on") {
        return true;
    }
    if (raw == "false" || raw == "0" || raw == "no" || raw == "off") {
        return false;
    }
    return default_val;
}

void IniConfig::set_string(std::string_view section, std::string_view key, std::string_view value) {
    data_[to_lower(section)][to_lower(key)] = std::string(value);
}

void IniConfig::set_int(std::string_view section, std::string_view key, int value) {
    data_[to_lower(section)][to_lower(key)] = std::to_string(value);
}

void IniConfig::set_bool(std::string_view section, std::string_view key, bool value) {
    data_[to_lower(section)][to_lower(key)] = value ? "true" : "false";
}

HubSettings IniConfig::to_hub_settings() const {
    HubSettings s{};
    s.language = get_string("SETTINGS", "language", "it");
    s.target_ip = get_string("HARDWARE", "volante_ip", "127.0.0.1");

    const int vport = get_int("HARDWARE", "volante_porta_udp", 20777);
    s.target_udp_port = static_cast<uint16_t>(std::clamp(vport, 1024, 65535));

    const int gport = get_int("SIMULATORE", "ascolto_porta_udp", 0);
    s.listen_udp_port = (gport >= 1024 && gport <= 65535) ? static_cast<uint16_t>(gport) : 0;

    const int hport = get_int("NETWORK", "http_port", 8080);
    s.http_port = static_cast<uint16_t>(std::clamp(hport, 1024, 65535));

    const int shift = get_int("NETWORK", "shift_pct", 94);
    s.shift_led_pct = static_cast<uint8_t>(std::clamp(shift, 85, 99));

    s.enable_pxn_hid = get_bool("HARDWARE", "enable_pxn_hid", true);
    s.enable_multi_wheel_hid = get_bool("HARDWARE", "enable_multi_wheel_hid", true);
    s.enable_f1_udp = get_bool("PROTOCOLLI", "f1_udp", true);
    s.enable_http_server = get_bool("NETWORK", "enable_http_server", true);
    return s;
}

void IniConfig::apply_hub_settings(const HubSettings& s) {
    set_string("SETTINGS", "language", s.language);
    set_string("HARDWARE", "volante_ip", s.target_ip);
    set_int("HARDWARE", "volante_porta_udp", s.target_udp_port);
    set_int("SIMULATORE", "ascolto_porta_udp", s.listen_udp_port);
    set_int("NETWORK", "http_port", s.http_port);
    set_int("NETWORK", "shift_pct", s.shift_led_pct);
    set_bool("HARDWARE", "enable_pxn_hid", s.enable_pxn_hid);
    set_bool("HARDWARE", "enable_multi_wheel_hid", s.enable_multi_wheel_hid);
    set_bool("PROTOCOLLI", "f1_udp", s.enable_f1_udp);
    set_bool("NETWORK", "enable_http_server", s.enable_http_server);
}

} // namespace telemetry::core
