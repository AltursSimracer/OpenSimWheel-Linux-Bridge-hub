#pragma once
#include "osw/udp_socket.hpp"
#include "osw/dash_state.hpp"
#include "osw/output_router.hpp"
#include <vector>
#include <array>
#include <cstdint>
#include <mutex>
#include <thread>
#include <span>
#include <stop_token>
#include <chrono>
#include <string>

namespace osw {

#pragma pack(push, 1)
struct LmuIncomingPacket {
    int32_t gear_raw;
    double  rpm_raw;
    double  max_rpm_raw;
    double  speed_raw;
    double  water_t;
    double  fuel_l;
    double  fuel_cap;
    double  rear_bias;
    double  bat_frac;
    double  boost_tq;
    uint8_t boost_state;
    uint8_t tc_val;
    uint8_t abs_val;
    int8_t  yellow_state;
    int8_t  max_sec_flag;
    uint8_t place;
    double  lap_dist;
    double  best_lap;
    double  last_lap;
    float   soc_pct;
    float   virt_en;
    uint8_t current_lap;
    uint8_t flap_act;
    uint8_t flap_leg;
    std::array<float, 20> wheels;
};
#pragma pack(pop)

static_assert(sizeof(LmuIncomingPacket) == 197, "LmuIncomingPacket deve essere esattamente 196 byte");

class LmuBridge {
public:
    LmuBridge();
    ~LmuBridge();

    void start_rest_poller();
    void stop_rest_poller();

    void process_packet(std::span<const uint8_t> packet,
                        const UdpSocket& out_sock,
                        const std::string& ip_display,
                        uint16_t porta_display,
                        DashState& dash_state,
                        std::mutex& dash_mtx,
                        MultiProtocolRouter& router) {
        process_packet(packet.data(), packet.size(), out_sock, ip_display, porta_display, dash_state, dash_mtx, router);
    }

    void process_packet(const uint8_t* data, size_t len,
                        const UdpSocket& out_sock,
                        const std::string& ip_display,
                        uint16_t porta_display,
                        DashState& dash_state,
                        std::mutex& dash_mtx,
                        MultiProtocolRouter& router);

private:
    void rest_poll_loop(std::stop_token stoken);

    std::chrono::steady_clock::time_point start_mono_;
    double last_slow_ts_{0.0};
    double prev_ers_{-1.0};
    uint32_t frame_id_{0};

    int hz_counter_{0};
    double hz_timer_{0.0};

    std::jthread rest_thread_;
    std::mutex rest_mtx_;
    double rest_ve_pct_{0.0};
    bool rest_attack_active_{false};
    int rest_pos_{1};
    int rest_spotter_left_{0};
    int rest_spotter_right_{0};
    double rest_gap_ahead_{0.0};
    double rest_gap_behind_{0.0};
    std::string rest_car_class_{""};
    std::vector<StandingsEntry> rest_standings_;
};

} // namespace osw
