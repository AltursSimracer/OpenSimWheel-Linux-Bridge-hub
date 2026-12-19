#pragma once

#include "osw/ini_config.hpp"
#include <string>
#include <string_view>

namespace osw {

enum class ShmConsent {
    Unset = 0,
    Allow = 1,
    Deny  = 2
};

class KernelShmGuard {
public:
    KernelShmGuard() = default;
    ~KernelShmGuard();

    KernelShmGuard(const KernelShmGuard&) = delete;
    KernelShmGuard& operator=(const KernelShmGuard&) = delete;

    void load_from_config(const IniConfig& cfg);
    void set_consent(ShmConsent c, IniConfig& cfg, const std::string& cfg_path);

    [[nodiscard]] ShmConsent consent() const noexcept { return consent_; }
    [[nodiscard]] bool is_open_by_us() const noexcept { return opened_by_us_; }

    // Legge il valore reale dal kernel Linux (/proc/sys/kernel/yama/ptrace_scope)
    [[nodiscard]] static int read_kernel_ptrace_scope() noexcept;

    // Apre (0) SOLO se consent == Allow && hub_running && game_running; richiude (1) appena uno dei due si chiude
    void sync_state(bool hub_running, bool game_running);

    // Forza chiusura immediata a 1 (es. alla chiusura dell'Hub)
    void force_close();

private:
    static bool apply_kernel_value(int val);

    ShmConsent consent_{ShmConsent::Unset};
    bool opened_by_us_{false};
};

} // namespace osw
