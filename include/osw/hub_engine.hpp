#pragma once

#include "osw/dash_state.hpp"
#include "osw/ini_config.hpp"
#include "osw/kernel_shm_guard.hpp"
#include "osw/output_router.hpp"
#include "osw/web_server.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace osw {

struct HubRuntimeConfig {
    std::string lingua{"it"};
    std::string ip_nic{"127.0.0.1"};
    std::string ip_display{};
    uint16_t porta_disp{20777};
    uint16_t porta_gioco{0};
    std::string output_mode{"Auto / All (UDP + USB + Web)"};
    std::string sim_selezionato{"AUTO (Auto-Detect Tutti i Sim)"};
};

class HubEngine {
public:
    explicit HubEngine(std::filesystem::path root_dir);
    ~HubEngine();

    HubEngine(const HubEngine&) = delete;
    HubEngine& operator=(const HubEngine&) = delete;

    bool initialize();
    bool start();
    void stop();

    [[nodiscard]] bool is_running() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] uint16_t web_port() const noexcept { return web_port_; }
    [[nodiscard]] std::string active_sim() const;
    [[nodiscard]] DashState snapshot_state() const;

    [[nodiscard]] HubRuntimeConfig& runtime_config() noexcept { return rcfg_; }
    [[nodiscard]] const HubRuntimeConfig& runtime_config() const noexcept { return rcfg_; }
    [[nodiscard]] IniConfig& main_config() noexcept { return cfg_; }
    [[nodiscard]] const std::filesystem::path& main_config_path() const noexcept { return cfg_path_; }
    [[nodiscard]] const std::vector<std::string>& available_sims() const noexcept { return elenco_sim_; }
    [[nodiscard]] const std::map<std::string, std::string>& available_languages() const noexcept { return mappa_lingue_; }
    [[nodiscard]] MultiProtocolRouter& router() noexcept { return router_; }
    [[nodiscard]] KernelShmGuard& shm_guard() noexcept { return shm_guard_; }
    [[nodiscard]] LiveDashServer* web_server() noexcept { return web_server_.get(); }

    void pulse_idle_wheel_link();

private:
    void rotary_worker(std::stop_token st);
    void telemetry_worker(std::stop_token st);

    std::filesystem::path root_dir_;
    std::filesystem::path cfg_path_;
    std::filesystem::path bridge_cfg_path_;
    std::filesystem::path web_dir_;

    IniConfig cfg_;
    IniConfig bridge_cfg_;
    HubRuntimeConfig rcfg_;
    std::vector<std::string> elenco_sim_;
    std::map<std::string, std::string> mappa_lingue_;

    mutable std::mutex dash_mtx_;
    DashState dash_state_{};

    mutable std::mutex active_sim_mtx_;
    std::string active_sim_name_{"AUTO"};

    MultiProtocolRouter router_;
    KernelShmGuard shm_guard_;
    std::unique_ptr<LiveDashServer> web_server_;
    uint16_t web_port_{8080};

    std::atomic<bool> initialized_{false};
    std::atomic<bool> running_{false};
    std::jthread rotary_thread_;
    std::jthread telemetry_thread_;
};

} // namespace osw
