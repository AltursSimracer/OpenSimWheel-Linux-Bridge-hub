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

#pragma pack(push, 1)
struct R3eBasePacket {
    std::array<char, 4> magic;      // "R3EM"
    int32_t rpm;
    int32_t max_rpm;
    float   speed_f;
    int32_t gear_raw;
    float   fuel_l;
    float   max_fuel_l;
    float   curr_lap_s;
    float   last_lap_s;
    float   best_lap_s;
    float   s1_s;
    float   s2_s;
    int32_t current_lap;
    int32_t pos;
    float   lap_progress;
    float   t_fl;
    float   t_fr;
    float   t_rl;
    float   t_rr;
    float   air_t;
    float   track_t;
};
#pragma pack(pop)

static_assert(sizeof(R3eBasePacket) == 84, "R3eBasePacket deve essere 84 byte");

class RrreBridge {
public:
    RrreBridge();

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

    TyreEmaFilter ema_main_;
    TyreEmaFilter ema_inner_;
    TyreEmaFilter ema_mid_;
    TyreEmaFilter ema_outer_;

    int last_fuel_lap_{-1};
    double start_fuel_{-1.0};
    std::vector<double> fuel_history_;

    double seen_s1_{0.0};
    double seen_s2_{0.0};
    double last_s3_{0.0};

    int hz_counter_{0};
    double hz_timer_{0.0};
};

} // namespace osw
