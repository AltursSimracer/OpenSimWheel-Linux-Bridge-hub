/*
 * OpenSimWheel HUB 2 - Telemetry & Direct Drive Control Suite
 * Copyright (C) 2026 AltursSimracer
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://gnu.org>.
 */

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
