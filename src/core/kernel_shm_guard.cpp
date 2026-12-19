#include "osw/kernel_shm_guard.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace osw {

KernelShmGuard::~KernelShmGuard() {
    force_close();
}

void KernelShmGuard::load_from_config(const IniConfig& cfg) {
    const std::string val = cfg.get("SECURITY", "shm_kernel_consent", "unset");
    if (val == "allow") consent_ = ShmConsent::Allow;
    else if (val == "deny") consent_ = ShmConsent::Deny;
    else consent_ = ShmConsent::Unset;
}

void KernelShmGuard::set_consent(ShmConsent c, IniConfig& cfg, const std::string& cfg_path) {
    consent_ = c;
    const char* s = "unset";
    if (c == ShmConsent::Allow) s = "allow";
    else if (c == ShmConsent::Deny) s = "deny";
    cfg.set("SECURITY", "shm_kernel_consent", s);
    (void)cfg.save(cfg_path);

    if (consent_ != ShmConsent::Allow) {
        force_close();
    }
}

int KernelShmGuard::read_kernel_ptrace_scope() noexcept {
#ifdef _WIN32
    return 0;
#else
    std::ifstream f("/proc/sys/kernel/yama/ptrace_scope");
    int v = 1;
    if (f.is_open() && (f >> v)) {
        return v;
    }
    return 1;
#endif
}

bool KernelShmGuard::apply_kernel_value(int val) {
#ifdef _WIN32
    (void)val;
    return true;
#else
    if (read_kernel_ptrace_scope() == val) return true;
    const std::string vstr = (val == 0) ? "0" : "1";

    // 1. Se l'helper dedicato /usr/local/bin/osw-shm-ctl è installato con regola sudoers NOPASSWD
    std::error_code ec;
    if (fs::exists("/usr/local/bin/osw-shm-ctl", ec)) {
        const std::string mode = (val == 0) ? "open" : "close";
        const std::string cmd = "sudo -n /usr/local/bin/osw-shm-ctl " + mode + " >/dev/null 2>&1";
        if (std::system(cmd.c_str()) == 0) {
            return read_kernel_ptrace_scope() == val;
        }
    }

    // 2. Fallback: pkexec / sudo -n sysctl diretto
    const std::string cmd_sudo = "sudo -n sysctl -w kernel.yama.ptrace_scope=" + vstr + " >/dev/null 2>&1";
    if (std::system(cmd_sudo.c_str()) == 0) {
        return read_kernel_ptrace_scope() == val;
    }

    const std::string cmd_pk = "pkexec sysctl -w kernel.yama.ptrace_scope=" + vstr + " >/dev/null 2>&1";
    if (std::system(cmd_pk.c_str()) == 0) {
        return read_kernel_ptrace_scope() == val;
    }
    return false;
#endif
}

void KernelShmGuard::sync_state(bool hub_running, bool game_running) {
    const bool want_open = (consent_ == ShmConsent::Allow) && hub_running && game_running;
    if (want_open && !opened_by_us_) {
        if (apply_kernel_value(0)) {
            opened_by_us_ = true;
        }
    } else if (!want_open && opened_by_us_) {
        force_close();
    }
}

void KernelShmGuard::force_close() {
    if (opened_by_us_) {
        (void)apply_kernel_value(1);
        opened_by_us_ = false;
    }
}

} // namespace osw
