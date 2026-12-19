#pragma once
#include "osw/dash_state.hpp"
#include "osw/udp_socket.hpp"
#include "osw/DeltaTracker.hpp"
#include "osw/lap_analyzer.hpp"
#include "osw/session_timing.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace osw {

struct LapHistoryEntry {
    int lap{1};
    double time{0.0};
    double s1{0.0};
    double s2{0.0};
    double s3{0.0};
};

class LiveDashServer {
public:
    LiveDashServer(DashState& shared_state, std::mutex& state_mutex, std::filesystem::path web_dir);
    ~LiveDashServer();

    LiveDashServer(const LiveDashServer&) = delete;
    LiveDashServer& operator=(const LiveDashServer&) = delete;

    [[nodiscard]] bool start(uint16_t port = 8080);
    void stop();
    [[nodiscard]] bool is_running() const noexcept { return running_.load(std::memory_order_acquire); }

    void set_default_dash(std::string_view dash) {
        std::lock_guard<std::mutex> lk(mtx_);
        default_dash_.assign(dash);
    }
    [[nodiscard]] std::string default_dash() const {
        std::lock_guard<std::mutex> lk(mtx_);
        return default_dash_;
    }

private:
    void accept_loop(std::stop_token stoken);
    void handle_client(SocketHandle client_fd);
    std::string build_telemetry_json();

    DashState& state_;
    std::mutex& mtx_;
    std::filesystem::path web_dir_;
    std::string default_dash_{"auto"};
    std::atomic<SocketHandle> server_fd_{INVALID_SOCK};
    std::atomic<bool> running_{false};
    std::atomic<int> active_workers_{0};
    std::jthread accept_thread_;
    std::vector<LapHistoryEntry> lap_history_;
    DeltaTracker delta_tracker_;
    LapAnalyzer lap_analyzer_;
    SessionTimingEngine session_timing_;
    std::pair<std::string, std::string> last_session_{"", ""};
};

} // namespace osw
