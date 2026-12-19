#include "osw/proton_satellites.hpp"

#include <array>
#include <cstdlib>
#include <fstream>
#include <string_view>

namespace fs = std::filesystem;

namespace osw {

namespace {

[[nodiscard]] std::vector<fs::path> collect_steam_roots() {
    std::vector<fs::path> roots;
    const char* home_c = std::getenv("HOME");
    const fs::path home = home_c ? fs::path(home_c) : fs::path{};

    if (!home.empty()) {
        roots.push_back(home / ".local/share/Steam");
        roots.push_back(home / ".steam/root");
        roots.push_back(home / ".steam/steam");
        roots.push_back(home / ".var/app/com.valvesoftware.Steam/.local/share/Steam");
    }

    // Scansiona anche dischi esterni (/run/media e /mnt)
    std::error_code ec;
    for (const auto& base_mount : {fs::path("/run/media"), fs::path("/mnt")}) {
        if (!fs::exists(base_mount, ec)) continue;
        for (const auto& lvl1 : fs::directory_iterator(base_mount, ec)) {
            if (!lvl1.is_directory(ec)) continue;
            roots.push_back(lvl1.path());
            roots.push_back(lvl1.path() / "SteamLibrary");
            for (const auto& lvl2 : fs::directory_iterator(lvl1.path(), ec)) {
                if (!lvl2.is_directory(ec)) continue;
                roots.push_back(lvl2.path());
                roots.push_back(lvl2.path() / "SteamLibrary");
            }
        }
    }
    return roots;
}

[[nodiscard]] fs::path find_prefix_for_appid(const std::vector<fs::path>& roots, std::string_view appid) {
    std::error_code ec;
    for (const auto& r : roots) {
        const fs::path pfx = r / "steamapps/compatdata" / appid / "pfx";
        if (fs::exists(pfx, ec) && fs::is_directory(pfx, ec)) {
            return pfx;
        }
    }
    return {};
}

} // namespace

std::vector<SatelliteStatus> ProtonSatelliteManager::scan_all() {
    struct Spec { const char* code; const char* appid; const char* exe; };
    constexpr std::array<Spec, 7> specs{{
        {"LMU",   "2399420", "lmu_shm_sender.exe"},
        {"ACC",   "805550",  "acc_shm_sender.exe"},
        {"AC",    "244210",  "ac_shm_sender.exe"},
        {"ACEvo", "3058630", "acevo_shm_sender.exe"},
        {"RRRE",  "211500",  "rrre_shm_sender.exe"},
        {"rF2",   "365960",  "rf2_shm_sender.exe"},
        {"PMR",   "299970",  "pmr_udp_sender.exe"}
    }};

    const auto roots = collect_steam_roots();
    std::vector<SatelliteStatus> out;
    out.reserve(specs.size());

    std::error_code ec;
    for (const auto& sp : specs) {
        SatelliteStatus st{};
        st.code = sp.code;
        st.appid = sp.appid;
        st.exe_name = sp.exe;
        const fs::path pfx = find_prefix_for_appid(roots, sp.appid);
        if (!pfx.empty()) {
            st.prefix_found = true;
            st.installed = fs::exists(pfx / "drive_c/osw_shm" / sp.exe, ec);
        }
        out.push_back(std::move(st));
    }
    return out;
}

bool ProtonSatelliteManager::run_installer(const fs::path& root_dir) {
#ifdef _WIN32
    (void)root_dir;
    return false;
#else
    std::error_code ec;
    const fs::path script = root_dir / "scripts/installa_satelliti_proton.sh";
    if (!fs::exists(script, ec)) return false;
    const std::string cmd = "bash \"" + script.string() + "\" >/dev/null 2>&1";
    return std::system(cmd.c_str()) == 0;
#endif
}

} // namespace osw
