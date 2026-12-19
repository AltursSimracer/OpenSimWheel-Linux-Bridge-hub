#pragma once
#include "osw/udp_socket.hpp"
#include "osw/dash_state.hpp"
#include "osw/output_router.hpp"
#include <chrono>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>

namespace osw {

class ConsoleBridge {
public:
    ConsoleBridge();

    // Invia heartbeat "A" verso la PS5/PS4 per mantenere attivo lo stream GT7
    void send_gt7_heartbeat(const UdpSocket& sock, const std::string& console_ip, uint16_t port = 33739);

    void process_packet(std::span<const uint8_t> packet,
                        const UdpSocket& out_sock,
                        const std::string& ip_display,
                        uint16_t porta_display,
                        DashState& dash_state,
                        std::mutex& dash_mtx,
                        MultiProtocolRouter& router);

private:
    void handle_gt7(std::span<const uint8_t> raw, DashState& st);
    void handle_ea_f1(std::span<const uint8_t> raw, DashState& st);
    void handle_forza(std::span<const uint8_t> raw, DashState& st);

    std::chrono::steady_clock::time_point start_mono_;
    std::chrono::steady_clock::time_point last_hb_{};
    uint32_t frame_id_{0};
    int hz_counter_{0};
    double hz_timer_{0.0};
};

} // namespace osw
