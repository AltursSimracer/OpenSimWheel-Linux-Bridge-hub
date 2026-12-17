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
