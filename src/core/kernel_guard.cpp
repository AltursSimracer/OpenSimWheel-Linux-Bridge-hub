#include "core/kernel_guard.hpp"
#include <cstdlib>
#include <fstream>

namespace telemetry::core {

KernelMemoryGuard::~KernelMemoryGuard() noexcept {
    restore_on_exit();
}

int KernelMemoryGuard::read_ptrace_scope() noexcept {
#ifdef _WIN32
    return 0;
#else
    std::ifstream f("/proc/sys/kernel/yama/ptrace_scope");
    if (!f.is_open()) {
        return -1;
    }
    int val = -1;
    f >> val;
    return val;
#endif
}

bool KernelMemoryGuard::is_memory_read_unlocked() noexcept {
    const int scope = read_ptrace_scope();
    return scope == 0 || scope == -1;
}

bool KernelMemoryGuard::enable_for_session() {
#ifdef _WIN32
    return true;
#else
    if (is_memory_read_unlocked()) {
        return true;
    }
    // Modifica temporanea solo in RAM (-w, non scrive su /etc/sysctl.d)
    const int rc = std::system("pkexec sysctl -w kernel.yama.ptrace_scope=0 >/dev/null 2>&1");
    if (rc == 0 && is_memory_read_unlocked()) {
        unlocked_by_us_ = true;
        return true;
    }
    return false;
#endif
}

void KernelMemoryGuard::restore_on_exit() noexcept {
#ifndef _WIN32
    if (unlocked_by_us_) {
        (void)std::system("pkexec sysctl -w kernel.yama.ptrace_scope=1 >/dev/null 2>&1");
        unlocked_by_us_ = false;
    }
#endif
}

} // namespace telemetry::core
