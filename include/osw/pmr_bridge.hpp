#pragma once
#include "osw/udp_socket.hpp"
#include "osw/dash_state.hpp"
#include "osw/output_router.hpp"
#include "osw/telemetry_math.hpp"
#include <cstdint>
#include <mutex>
#include <chrono>
#include <vector>
#include <string>

namespace osw {

    class PmrBridge {
    public:
        PmrBridge();

        void process_packet(const uint8_t* data, size_t len,
                            const UdpSocket& out_sock,
                            const std::string& ip_display,
                            uint16_t porta_display,
                            DashState& dash_state,
                            std::mutex& dash_mtx,
                            MultiProtocolRouter& router);

    private:
        std::chrono::steady_clock::time_point start_mono_;
        uint32_t frame_id_{0};

        TyreEmaFilter ema_;
        double vel_filtrata_{0.0};
        int vel_mostrata_{0};
        double last_vel_ts_{0.0};

        double lap_progress_{0.0};
        double prev_progress_{0.0};
        double lap_start_ts_{-1.0};
        double curr_lap_time_{0.0};
        double last_lap_time_{0.0};
        double best_lap_time_{0.0};
        int s1_time_ms_{0};
        int s2_time_ms_{0};
        int s3_time_ms_{0};
        int current_lap_{1};

        int track_len_m_{5412};
        int air_temp_c_{22};
        int track_temp_c_{25};

        double fuel_capacity_{60.0};
        double fuel_lap_start_{-1.0};
        std::vector<double> fuel_history_;

        double ultimo_mov_ts_{0.0};
        int hz_counter_{0};
        double hz_timer_{0.0};
    };

} // namespace osw
