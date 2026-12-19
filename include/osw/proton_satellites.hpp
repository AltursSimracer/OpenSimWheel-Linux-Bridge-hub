#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace osw {

struct SatelliteStatus {
    std::string code;
    std::string appid;
    std::string exe_name;
    bool prefix_found{false};
    bool installed{false};
};

class ProtonSatelliteManager {
public:
    static std::vector<SatelliteStatus> scan_all();
    static bool run_installer(const std::filesystem::path& root_dir);
};

} // namespace osw
