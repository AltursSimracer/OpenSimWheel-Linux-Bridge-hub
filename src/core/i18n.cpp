#include "osw/i18n.hpp"
#include "osw/ini_config.hpp"

#include <algorithm>
#include <cctype>

namespace fs = std::filesystem;

namespace osw {

namespace {

[[nodiscard]] std::string to_lower_ascii(std::string_view sv) {
    std::string out{sv};
    std::ranges::transform(out, out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

} // namespace

void I18nManager::scan_directory(const fs::path& lang_dir) {
    lang_dir_ = lang_dir;
    available_.clear();
    catalogs_.clear();
    fallback_cache_.clear();

    std::error_code ec;
    if (!fs::exists(lang_dir_, ec) || !fs::is_directory(lang_dir_, ec)) {
        return;
    }

    for (const auto& entry : fs::directory_iterator(lang_dir_, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        if (entry.path().extension() != ".ini") continue;

        IniConfig ini;
        if (!ini.load(entry.path().string())) continue;

        std::string code = to_lower_ascii(ini.get("META", "code", entry.path().stem().string()));
        std::string name = ini.get("META", "name", code);

        std::map<std::string, std::string> entries;
        for (const auto& sec : ini.sections()) {
            if (sec == "META") continue;
            for (const auto& key : ini.keys(sec)) {
                entries[key] = ini.get(sec, key, "");
            }
        }

        catalogs_[code] = std::move(entries);
        available_.push_back(LangInfo{code, name, entry.path()});
    }

    std::ranges::sort(available_, [](const LangInfo& a, const LangInfo& b) {
        return a.code < b.code;
    });

    if (!catalogs_.contains(current_code_) && !available_.empty()) {
        current_code_ = available_.front().code;
    }
}

bool I18nManager::set_language(std::string_view code) {
    const std::string lc = to_lower_ascii(code);
    if (catalogs_.contains(lc)) {
        current_code_ = lc;
        return true;
    }
    return false;
}

const std::string& I18nManager::tr(const std::string& key, const std::string& fallback_text) const {
    if (auto it_cat = catalogs_.find(current_code_); it_cat != catalogs_.end()) {
        if (auto it_k = it_cat->second.find(key); it_k != it_cat->second.end() && !it_k->second.empty()) {
            return it_k->second;
        }
    }
    if (auto it_en = catalogs_.find("en"); it_en != catalogs_.end()) {
        if (auto it_k = it_en->second.find(key); it_k != it_en->second.end() && !it_k->second.empty()) {
            return it_k->second;
        }
    }
    auto [it_fb, _] = fallback_cache_.try_emplace(key, fallback_text);
    return it_fb->second;
}

const char* I18nManager::tr_cstr(const std::string& key, const char* fallback_text) const {
    return tr(key, fallback_text ? std::string(fallback_text) : std::string{}).c_str();
}

} // namespace osw
