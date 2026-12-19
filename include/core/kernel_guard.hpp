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

#pragma once
#include <string>

namespace telemetry::core {

class KernelMemoryGuard {
public:
    KernelMemoryGuard() noexcept = default;
    ~KernelMemoryGuard() noexcept;

    KernelMemoryGuard(const KernelMemoryGuard&) = delete;
    KernelMemoryGuard& operator=(const KernelMemoryGuard&) = delete;

    // Legge il valore attuale di /proc/sys/kernel/yama/ptrace_scope (-1 se non supportato/Windows)
    [[nodiscard]] static int read_ptrace_scope() noexcept;
    [[nodiscard]] static bool is_memory_read_unlocked() noexcept;

    // Abilita ptrace_scope=0 in RAM tramite pkexec (solo finche' l'Hub resta aperto)
    [[nodiscard]] bool enable_for_session();

    // Ripristina ptrace_scope=1 se era stato sbloccato da questa sessione
    void restore_on_exit() noexcept;

    [[nodiscard]] bool unlocked_by_this_session() const noexcept { return unlocked_by_us_; }

private:
    bool unlocked_by_us_{false};
};

} // namespace telemetry::core
