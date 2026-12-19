#pragma once
#include <string>
#include <map>
#include <vector>

namespace osw {

    class IniConfig {
    public:
        bool load(const std::string& filepath);
        bool save(const std::string& filepath) const;

        bool has_section(const std::string& section) const;
        std::vector<std::string> sections() const {
            std::vector<std::string> s;
            for (const auto& kv : data_) s.push_back(kv.first);
            return s;
        }
        bool has_option(const std::string& section, const std::string& key) const;
        std::vector<std::string> keys(const std::string& section) const {
            std::vector<std::string> k;
            if (auto it = data_.find(section); it != data_.end()) {
                for (const auto& kv : it->second) k.push_back(kv.first);
            }
            return k;
        }

        std::string get(const std::string& section, const std::string& key, const std::string& fallback = "") const;
        int get_int(const std::string& section, const std::string& key, int fallback = 0) const;
        bool get_bool(const std::string& section, const std::string& key, bool fallback = false) const;

        void set(const std::string& section, const std::string& key, const std::string& value);

    private:
        std::map<std::string, std::map<std::string, std::string>> data_;
    };

} // namespace osw
