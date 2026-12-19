#pragma once
#include "osw/udp_socket.hpp"
#include "osw/dash_state.hpp"
#include "osw/output_router.hpp"
#include "osw/telemetry_math.hpp"
#include <cstdint>
#include <mutex>
#include <chrono>
#include <vector>
#include <array>
#include <string>

namespace osw {

    class AccBridge {
    public:
        AccBridge();

        void send_handshake(const UdpSocket& sock, uint16_t acc_port = 9000, const std::string& target_ip = "127.0.0.1");

        void process_packet(const uint8_t* data, size_t len,
                            const UdpSocket& out_sock,
                            const std::string& ip_display,
                            uint16_t porta_display,
                            DashState& dash_state,
                            std::mutex& dash_mtx,
                            MultiProtocolRouter& router);

        int conn_id() const { return conn_id_; }
        double last_rx_ts() const { return last_rx_ts_; }
        double last_hs_ts() const { return last_hs_ts_; }
        void set_last_hs_ts(double ts) { last_hs_ts_ = ts; }

    private:
        void poll_shm_socket();

        std::chrono::steady_clock::time_point start_mono_;
        UdpSocket shm_sock_;
        bool shm_bound_{false};

        // Dati estratti dalla Shared Memory ACC (porta 9001)
        double shm_ts_{0.0};
        int shm_rpm_{0};
        int shm_max_rpm_{8200};
        int shm_gear_{1};
        int shm_speed_{0};
        double shm_fuel_{50.0};
        std::array<int, 4> shm_tyres_{75, 75, 75, 75};
        bool shm_has_imo_{false};
        std::array<std::array<double, 3>, 4> shm_imo_{};
        std::array<double, 4> shm_press_{0.0, 0.0, 0.0, 0.0};
        std::array<int, 4> shm_wear_{100, 100, 100, 100};
        int shm_tc_{0};
        int shm_abs_{0};
        double shm_bb_{0.0};
        int shm_engine_temp_{90};
        std::array<double, 4> shm_brakes_{350.0, 350.0, 350.0, 350.0};
        std::string shm_flag_{"none"};

        // Stato connessione UDP ACC (porta 9000)
        int conn_id_{-1};
        int player_car_{-1};
        int track_len_{5000};
        int air_temp_{22};
        int track_temp_{26};
        double last_hs_ts_{0.0};
        double last_rx_ts_{0.0};
        double last_slow_ts_{0.0};
        uint32_t frame_id_{0};

        TyreEmaFilter ema_main_;
        TyreEmaFilter ema_inner_;
        TyreEmaFilter ema_mid_;
        TyreEmaFilter ema_outer_;

        int last_fuel_lap_{-1};
        double start_fuel_{-1.0};
        std::vector<double> fuel_history_;
        double last_s3_{0.0};

        int hz_counter_{0};
        double hz_timer_{0.0};
    };

} // namespace osw
