#include "device/pxn/pxn_gt_one_protocol.hpp"
#include <algorithm>
#include <cmath>

namespace telemetry::device::pxn {

std::array<uint8_t, 63> PxnGtOneProtocol::make_simhub_mode_packet(bool enable) noexcept {
    std::array<uint8_t, 63> pkt{};
    pkt[0] = 0x01;
    pkt[1] = 0x13;
    pkt[2] = 0x04;
    pkt[3] = 0x01;
    pkt[4] = 0x01;
    pkt[5] = 0x01;
    pkt[6] = enable ? 0x01 : 0x00;
    return pkt;
}

std::array<uint8_t, 63> PxnGtOneProtocol::make_keepalive_packet() noexcept {
    std::array<uint8_t, 63> pkt{};
    pkt[0] = 0x01;
    pkt[1] = 0x81;
    pkt[2] = 0x02;
    return pkt;
}

std::array<std::array<uint8_t, 64>, 3> PxnGtOneProtocol::make_unlock_sequence() noexcept {
    std::array<std::array<uint8_t, 64>, 3> seq{};
    seq[0][0] = 0xD2; seq[0][1] = 0x01;
    seq[1][0] = 0xD2; seq[1][1] = 0x02; seq[1][2] = 0x01;
    seq[2][0] = 0xD0; seq[2][1] = 0x03;
    return seq;
}

PxnLedReports PxnGtOneProtocol::encode_telemetry(
    const TelemetryFrame& frame,
    uint32_t frame_counter,
    uint64_t elapsed_ms,
    uint8_t shift_threshold_pct) noexcept {

    PxnLedReports out{};

    double pct = 0.0;
    if (frame.led_pct > 0) {
        pct = static_cast<double>(frame.led_pct) / 100.0;
    } else if (frame.rpm > 0.0f) {
        const double safe_max = std::max(1000.0, static_cast<double>(frame.max_rpm));
        pct = ((static_cast<double>(frame.rpm) / safe_max) - 0.28) / 0.49;
    }
    pct = std::clamp(pct, 0.0, 1.0);

    const double clamped_shift = static_cast<double>(std::clamp<uint8_t>(shift_threshold_pct, 85, 99));
    const double shift_ratio = clamped_shift / 94.0;
    const double adj_pct = std::clamp(pct / shift_ratio, 0.0, 1.0);
    const int active_leds = static_cast<int>(std::round(adj_pct * 15.0));
    const bool shift_flash = (adj_pct >= 0.985) && (((elapsed_ms / 90ULL) % 2ULL) == 0ULL);

    const bool blink_fast = (((frame_counter / 4U) % 2U) == 0U);
    const bool blink_slow = (((frame_counter / 8U) % 2U) == 0U);

    // Pacchetto 15 LED RPM (0xD1 0x00 0x0F 0x01): Sequenza BLU -> ROSSO -> BLU
    out.rpm_bar[0] = 0xD1;
    out.rpm_bar[1] = 0x00;
    out.rpm_bar[2] = 0x0F;
    out.rpm_bar[3] = 0x01;

    const bool has_edge_flag = (frame.flag == FiaFlag::Yellow ||
                                frame.flag == FiaFlag::Blue ||
                                frame.flag == FiaFlag::Red ||
                                frame.flag == FiaFlag::Black);

    for (int i = 0; i < 15; ++i) {
        const std::size_t off = 4U + static_cast<std::size_t>(i) * 3U;
        if ((i == 0 || i == 14) && has_edge_flag) {
            if (blink_fast) {
                if (frame.flag == FiaFlag::Yellow) {
                    out.rpm_bar[off] = 0xFF; out.rpm_bar[off + 1] = 0xB0; out.rpm_bar[off + 2] = 0x00;
                } else if (frame.flag == FiaFlag::Blue) {
                    out.rpm_bar[off] = 0x00; out.rpm_bar[off + 1] = 0x50; out.rpm_bar[off + 2] = 0xFF;
                } else {
                    out.rpm_bar[off] = 0xFF; out.rpm_bar[off + 1] = 0x00; out.rpm_bar[off + 2] = 0x00;
                }
            }
        } else if (shift_flash) {
            out.rpm_bar[off] = 0x00; out.rpm_bar[off + 1] = 0x40; out.rpm_bar[off + 2] = 0xFF;
        } else if (i < active_leds) {
            if (i < 5) {
                // Primi 5 LED: BLU
                out.rpm_bar[off] = 0x10; out.rpm_bar[off + 1] = 0x40; out.rpm_bar[off + 2] = 0xFF;
            } else if (i < 10) {
                // 5 LED centrali: ROSSO
                out.rpm_bar[off] = 0xE0; out.rpm_bar[off + 1] = 0x00; out.rpm_bar[off + 2] = 0x00;
            } else {
                // Ultimi 5 LED: BLU
                out.rpm_bar[off] = 0x10; out.rpm_bar[off + 1] = 0x40; out.rpm_bar[off + 2] = 0xFF;
            }
        }
    }

    // Colore dinamico per i 18 pulsanti frontali
    RgbColor btn{0xFF, 0xFF, 0xFF};
    if (frame.flag == FiaFlag::Yellow) {
        btn = {static_cast<uint8_t>(blink_fast ? 0xFF : 0x20),
               static_cast<uint8_t>(blink_fast ? 0xB0 : 0x15),
               0x00};
    } else if (frame.flag == FiaFlag::Blue) {
        btn = {0x00,
               static_cast<uint8_t>(blink_fast ? 0x50 : 0x05),
               static_cast<uint8_t>(blink_fast ? 0xFF : 0x25)};
    } else if (frame.flag == FiaFlag::Red || frame.flag == FiaFlag::Black) {
        btn = {static_cast<uint8_t>(blink_fast ? 0xFF : 0x20), 0x00, 0x00};
    } else if (frame.flag == FiaFlag::Green) {
        btn = {0x00, 0xC0, 0x20};
    } else if (frame.flag == FiaFlag::White) {
        btn = {0xC0, 0xC0, 0xC0};
    } else if (frame.drs_active || frame.ers_active) {
        btn = {0x00, 0xE0, 0x30};
    } else if (frame.drs_available) {
        btn = {0x00, 0x90, 0x70};
    } else if (frame.fuel_laps_remaining > 0.05f && frame.fuel_laps_remaining < 2.0f) {
        btn = {static_cast<uint8_t>(blink_slow ? 0xFF : 0x40),
               static_cast<uint8_t>(blink_slow ? 0x55 : 0x10),
               0x00};
    }

    out.button_color = btn;

    out.buttons_bank1[0] = 0xD1;
    out.buttons_bank1[1] = 0x00;
    out.buttons_bank1[2] = 0x0C;
    out.buttons_bank1[3] = 0x11;
    for (int i = 0; i < 12; ++i) {
        const std::size_t off = 4U + static_cast<std::size_t>(i) * 3U;
        out.buttons_bank1[off] = btn.r;
        out.buttons_bank1[off + 1] = btn.g;
        out.buttons_bank1[off + 2] = btn.b;
    }

    out.buttons_bank2[0] = 0xD1;
    out.buttons_bank2[1] = 0x0C;
    out.buttons_bank2[2] = 0x06;
    out.buttons_bank2[3] = 0x11;
    for (int i = 0; i < 6; ++i) {
        const std::size_t off = 4U + static_cast<std::size_t>(i) * 3U;
        out.buttons_bank2[off] = btn.r;
        out.buttons_bank2[off + 1] = btn.g;
        out.buttons_bank2[off + 2] = btn.b;
    }

    return out;
}

} // namespace telemetry::device::pxn
