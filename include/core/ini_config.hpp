#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace telemetry::core {

struct HubSettings {
    std::string language{"it"};
    std::string target_ip{"127.0.0.1"};
    uint16_t target_udp_port{20777};
    uint16_t listen_udp_port{0}; // 0 = auto-sniffer porte standard (9001..9009, 7576)
    uint16_t http_port{8080};
    uint8_t shift_led_pct{94};
    bool enable_pxn_hid{true};
    bool enable_multi_wheel_hid{true};
    bool enable_f1_udp{true};
    bool enable_http_server{true};
};

class IniConfig {
public:
    IniConfig() = default;

    // Carica un file .ini dal disco (restituisce false se non esiste)
    [[nodiscard]] bool load(const std::string& filepath);

    // Salva tutte le sezioni e chiavi sul disco in modo sicuro
    [[nodiscard]] bool save(const std::string& filepath) const;

    // Estrae le impostazioni tipizzate del bridge con valori di default sicuri
    [[nodiscard]] HubSettings to_hub_settings() const;

    // Aggiorna i valori interni partendo da HubSettings
    void apply_hub_settings(const HubSettings& settings);

    [[nodiscard]] std::string get_string(std::string_view section, std::string_view key, std::string_view default_val = "") const;
    [[nodiscard]] int get_int(std::string_view section, std::string_view key, int default_val = 0) const;
    [[nodiscard]] bool get_bool(std::string_view section, std::string_view key, bool default_val = false) const;

    void set_string(std::string_view section, std::string_view key, std::string_view value);
    void set_int(std::string_view section, std::string_view key, int value);
    void set_bool(std::string_view section, std::string_view key, bool value);

private:
    // section -> (key -> value)
    std::map<std::string, std::map<std::string, std::string>> data_;

    [[nodiscard]] static std::string trim(std::string_view sv);
    [[nodiscard]] static std::string to_lower(std::string_view sv);
};

} // namespace telemetry::core
