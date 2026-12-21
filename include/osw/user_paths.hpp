#pragma once
#include <filesystem>
#include <cstdlib>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#pragma comment(lib, "Ole32.lib")
#endif

namespace osw::paths {
inline std::filesystem::path user_data_dir() {
    std::error_code ec;
#ifdef _WIN32
    PWSTR path_tmp = nullptr;
    if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path_tmp)) && path_tmp) {
        std::filesystem::path p(path_tmp);
        ::CoTaskMemFree(path_tmp);
        p /= L"OpenSimWheel";
        std::filesystem::create_directories(p, ec);
        return p;
    }
    return std::filesystem::current_path();
#else
    const char* home = std::getenv("HOME");
    std::filesystem::path p = home ? std::filesystem::path(home) / ".config" / "opensimwheel" : std::filesystem::current_path();
    std::filesystem::create_directories(p, ec);
    return p;
#endif
}

inline std::filesystem::path exe_resource_dir(const std::filesystem::path& fallback) {
    std::error_code ec;
#ifdef _WIN32
    wchar_t wbuf[MAX_PATH]{};
    const DWORD len = ::GetModuleFileNameW(nullptr, wbuf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        auto dir = std::filesystem::path(wbuf).parent_path();
        if (std::filesystem::exists(dir / "web", ec) || std::filesystem::exists(dir / "lang", ec)) {
            return dir;
        }
    }
#endif
    return fallback;
}
} // namespace osw::paths