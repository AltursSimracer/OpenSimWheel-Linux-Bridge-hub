#pragma once
#include "osw/udp_socket.hpp"
#include "osw/dash_state.hpp"
#include "osw/output_router.hpp"
#include <cstdint>
#include <mutex>
#include <thread>
#include <atomic>
#include <chrono>
#include <vector>
#include <array>
#include <map>
#include <string>
#ifdef _WIN32
#include <windows.h>
namespace osw { using ProcessId = DWORD; }
#else
#include <sys/types.h>
namespace osw { using ProcessId = pid_t; }
#endif

namespace osw {

    class Rf2Bridge {
    public:
        Rf2Bridge();
        ~Rf2Bridge();

        void stop();

        void tick(const UdpSocket& out_sock,
                  const std::string& ip_display,
                  uint16_t porta_display,
                  DashState& dash_state,
                  std::mutex& dash_mtx,
                  MultiProtocolRouter& router);

    private:
        void http_poll_loop();
        void bg_scan_worker(ProcessId target_pid);
        double filter_temp(const std::string& key, double raw_val, double fallback = 28.0, double alpha = 0.25);

        std::chrono::steady_clock::time_point start_mono_;
        uint32_t frame_id_{0};

        ProcessId pid_{0};
        bool is_lmu_{false};
        uintptr_t engine_addr_{0};
        uintptr_t gear_addr_{0};
        uintptr_t wheels_addr_{0};
        uintptr_t bat_addr_{0};

        std::atomic<bool> scan_running_{false};
        double last_scan_ts_{0.0};
        double last_slow_ts_{0.0};

        std::atomic<bool> http_running_{false};
        std::thread http_thread_;
        std::mutex rest_mtx_;

        int track_len_m_{5800};
        int air_temp_{22};
        int track_temp_{28};
        int active_port_{5397};
        std::string cached_player_json_;

        int max_rpm_{8500};
        bool prev_in_garage_{true};
        std::string last_veh_;

        double last_valid_s1_{0.0};
        double last_valid_s2_{0.0};
        double local_lap_start_{-1.0};
        int local_last_lap_{-1};
        double local_last_dist_{0.0};
        double prev_rest_lap_{0.0};
        double prev_ers_{-1.0};

        std::map<std::string, double> tyre_ema_;
        int fuel_last_lap_{-1};
        double fuel_last_val_{-1.0};
        double fuel_start_val_{-1.0};
        std::vector<double> fuel_history_;

        int hz_counter_{0};
        double hz_timer_{0.0};
    };

} // namespace osw
