#pragma once
#include "osw/ini_config.hpp"
#include <string>
#include <vector>
#include <map>

namespace osw {

    bool ip_valido(const std::string& ip);
    std::string rileva_ip_pc();
    std::string rileva_ip_cablato();
    std::string rileva_ip_wifi();
    std::string cerca_display_in_rete(const std::string& ip_pc);
    std::string rileva_gioco_attivo();

    std::map<std::string, std::string> ottieni_testi_lingua(const IniConfig& cfg, const std::string& lingua);
    int lancia_finestra_zenity(const std::vector<std::string>& opzioni, const std::string& lingua, std::string* stdout_out = nullptr);

} // namespace osw
