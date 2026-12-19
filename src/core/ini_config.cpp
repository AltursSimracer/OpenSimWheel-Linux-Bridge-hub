#include "osw/ini_config.hpp"
#include <fstream>
#include <algorithm>
#include <cctype>

namespace osw {

    static std::string trim(const std::string& s) {
        size_t start = 0;
        while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
        size_t end = s.size();
        while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
        return s.substr(start, end - start);
    }

    bool IniConfig::load(const std::string& filepath) {
        std::ifstream in(filepath);
        if (!in.is_open()) return false;

        std::string line, current_section;
        while (std::getline(in, line)) {
            std::string t = trim(line);
            if (t.empty() || t.front() == '#' || t.front() == ';') continue;
            if (t.front() == '[' && t.back() == ']') {
                current_section = trim(t.substr(1, t.size() - 2));
                data_[current_section];
            } else if (!current_section.empty()) {
                size_t eq = t.find('=');
                if (eq != std::string::npos) {
                    std::string k = trim(t.substr(0, eq));
                    std::string v = trim(t.substr(eq + 1));
                    data_[current_section][k] = v;
                }
            }
        }
        return true;
    }

    bool IniConfig::save(const std::string& filepath) const {
        std::ofstream out(filepath);
        if (!out.is_open()) return false;
        for (const auto& [sec, kvs] : data_) {
            out << "[" << sec << "]\n";
            for (const auto& [k, v] : kvs) {
                out << k << " = " << v << "\n";
            }
            out << "\n";
        }
        return true;
    }

    bool IniConfig::has_section(const std::string& section) const {
        return data_.find(section) != data_.end();
    }

    bool IniConfig::has_option(const std::string& section, const std::string& key) const {
        auto it = data_.find(section);
        if (it == data_.end()) return false;
        return it->second.find(key) != it->second.end();
    }

    std::string IniConfig::get(const std::string& section, const std::string& key, const std::string& fallback) const {
        auto it = data_.find(section);
        if (it == data_.end()) return fallback;
        auto kit = it->second.find(key);
        if (kit == it->second.end()) return fallback;
        return kit->second;
    }

    int IniConfig::get_int(const std::string& section, const std::string& key, int fallback) const {
        std::string v = get(section, key, "");
        if (v.empty()) return fallback;
        try {
            return std::stoi(v);
        } catch (...) {
            return fallback;
        }
    }

    bool IniConfig::get_bool(const std::string& section, const std::string& key, bool fallback) const {
        std::string v = get(section, key, "");
        if (v.empty()) return fallback;
        std::transform(v.begin(), v.end(), v.begin(), ::tolower);
        if (v == "true" || v == "1" || v == "yes" || v == "on") return true;
        if (v == "false" || v == "0" || v == "no" || v == "off") return false;
        return fallback;
    }

    void IniConfig::set(const std::string& section, const std::string& key, const std::string& value) {
        data_[section][key] = value;
    }

} // namespace osw
