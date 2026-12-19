#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace osw {

struct LangInfo {
    std::string code;
    std::string name;
    std::filesystem::path file_path;
};

class I18nManager {
public:
    I18nManager() = default;

    // Scansiona la cartella lang/ e carica tutti i file .ini disponibili
    void scan_directory(const std::filesystem::path& lang_dir);

    // Seleziona la lingua attiva (es. "it", "en", "pt"...) con fallback su "en"
    bool set_language(std::string_view code);

    // Restituisce la traduzione per key, con fallback su EN e poi su fallback_text
    [[nodiscard]] const std::string& tr(const std::string& key, const std::string& fallback_text) const;
    [[nodiscard]] const char* tr_cstr(const std::string& key, const char* fallback_text) const;

    [[nodiscard]] const std::string& current_code() const noexcept { return current_code_; }
    [[nodiscard]] const std::vector<LangInfo>& languages() const noexcept { return available_; }

private:
    std::filesystem::path lang_dir_;
    std::string current_code_{"en"};
    std::vector<LangInfo> available_;
    std::map<std::string, std::map<std::string, std::string>> catalogs_;
    mutable std::map<std::string, std::string> fallback_cache_;
};

} // namespace osw
