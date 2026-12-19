#include "osw/console_bridge.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace osw {

namespace {

template <typename T>
[[nodiscard]] T read_le(std::span<const uint8_t> buf, std::size_t off, T fb = T{}) noexcept {
    if (off + sizeof(T) > buf.size()) return fb;
    T v{};
    std::memcpy(&v, buf.data() + off, sizeof(T));
    return v;
}

[[nodiscard]] float read_f32_safe(std::span<const uint8_t> buf, std::size_t off, float fb = 0.0f) noexcept {
    const float v = read_le<float>(buf, off, fb);
    return std::isfinite(v) ? v : fb;
}

[[nodiscard]] constexpr uint32_t rotl32(uint32_t v, int c) noexcept {
    return (v << c) | (v >> (32 - c));
}

void salsa20_block(std::array<uint8_t, 64>& out, const std::array<uint32_t, 16>& in) noexcept {
    auto x = in;
    for (int i = 0; i < 10; ++i) {
        x[ 4] ^= rotl32(x[ 0] + x[12],  7); x[ 8] ^= rotl32(x[ 4] + x[ 0],  9);
        x[12] ^= rotl32(x[ 8] + x[ 4], 13); x[ 0] ^= rotl32(x[12] + x[ 8], 18);
        x[ 9] ^= rotl32(x[ 5] + x[ 1],  7); x[13] ^= rotl32(x[ 9] + x[ 5],  9);
        x[ 1] ^= rotl32(x[13] + x[ 9], 13); x[ 5] ^= rotl32(x[ 1] + x[13], 18);
        x[14] ^= rotl32(x[10] + x[ 6],  7); x[ 2] ^= rotl32(x[14] + x[10],  9);
        x[ 6] ^= rotl32(x[ 2] + x[14], 13); x[10] ^= rotl32(x[ 6] + x[ 2], 18);
        x[ 3] ^= rotl32(x[15] + x[11],  7); x[ 7] ^= rotl32(x[ 3] + x[15],  9);
        x[11] ^= rotl32(x[ 7] + x[ 3], 13); x[15] ^= rotl32(x[11] + x[ 7], 18);

        x[ 1] ^= rotl32(x[ 0] + x[ 3],  7); x[ 2] ^= rotl32(x[ 1] + x[ 0],  9);
        x[ 3] ^= rotl32(x[ 2] + x[ 1], 13); x[ 0] ^= rotl32(x[ 3] + x[ 2], 18);
        x[ 6] ^= rotl32(x[ 5] + x[ 4],  7); x[ 7] ^= rotl32(x[ 6] + x[ 5],  9);
        x[ 4] ^= rotl32(x[ 7] + x[ 6], 13); x[ 5] ^= rotl32(x[ 4] + x[ 7], 18);
        x[11] ^= rotl32(x[10] + x[ 9],  7); x[ 8] ^= rotl32(x[11] + x[10],  9);
        x[ 9] ^= rotl32(x[ 8] + x[11], 13); x[10] ^= rotl32(x[ 9] + x[ 8], 18);
        x[12] ^= rotl32(x[15] + x[14],  7); x[13] ^= rotl32(x[12] + x[15],  9);
        x[14] ^= rotl32(x[13] + x[12], 13); x[15] ^= rotl32(x[14] + x[13], 18);
    }
    for (std::size_t i = 0; i < 16; ++i) {
        const uint32_t w = x[i] + in[i];
        out[i * 4 + 0] = static_cast<uint8_t>(w & 0xFFu);
        out[i * 4 + 1] = static_cast<uint8_t>((w >> 8) & 0xFFu);
        out[i * 4 + 2] = static_cast<uint8_t>((w >> 16) & 0xFFu);
        out[i * 4 + 3] = static_cast<uint8_t>((w >> 24) & 0xFFu);
    }
}

bool decrypt_gt7_packet(std::span<const uint8_t> enc, std::array<uint8_t, 296>& dec) noexcept {
    if (enc.size() < 296) return false;
    static constexpr char kKey[] = "Simulator Interface Packet GT7 ver 0.0";
    const uint32_t iv1 = read_le<uint32_t>(enc, 0x40, 0);
    const uint32_t iv2 = iv1 ^ 0xDEADBEAFu;

    std::array<uint32_t, 16> state{};
    state[0]  = 0x61707865u; // "expa"
    state[5]  = 0x3320646Eu; // "nd 3"
    state[10] = 0x79622D32u; // "2-by"
    state[15] = 0x6B206574u; // "te k"
    for (std::size_t i = 0; i < 4; ++i) {
        std::memcpy(&state[1 + i], kKey + i * 4, 4);
        std::memcpy(&state[11 + i], kKey + 16 + i * 4, 4);
    }
    state[6] = iv2;
    state[7] = iv1;
    state[9] = 0;

    for (std::size_t blk = 0; blk < 5; ++blk) {
        state[8] = static_cast<uint32_t>(blk);
        std::array<uint8_t, 64> ks{};
        salsa20_block(ks, state);
        const std::size_t base = blk * 64;
        const std::size_t lim = std::min<std::size_t>(64, 296 - base);
        for (std::size_t j = 0; j < lim; ++j) {
            dec[base + j] = enc[base + j] ^ ks[j];
        }
    }
    return read_le<uint32_t>(dec, 0, 0) == 0x47375330u; // "0S7G"
}

} // namespace

ConsoleBridge::ConsoleBridge() : start_mono_(std::chrono::steady_clock::now()) {}

void ConsoleBridge::send_gt7_heartbeat(const UdpSocket& sock, const std::string& console_ip, uint16_t port) {
    if (console_ip.empty()) return;
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration<double>(now - last_hb_).count() < 1.0) return;
    last_hb_ = now;
    const uint8_t hb = static_cast<uint8_t>('A');
    (void)sock.send_to(std::span<const uint8_t>{&hb, 1}, console_ip, port);
}

void ConsoleBridge::handle_gt7(std::span<const uint8_t> raw, DashState& st) {
    std::array<uint8_t, 296> dec{};
    if (!decrypt_gt7_packet(raw, dec)) return;
    const std::span<const uint8_t> b{dec};

    st.sim = "GT7 (PS5)";
    const float speed_ms = std::clamp(read_f32_safe(b, 0x4C, 0.0f), 0.0f, 160.0f);
    st.speed = static_cast<int>(std::lround(speed_ms * 3.6f));
    st.rpm = std::clamp(static_cast<int>(std::lround(read_f32_safe(b, 0x3C, 0.0f))), 0, 25000);
    const int rev_max = static_cast<int>(read_le<uint16_t>(b, 0x8A, 8500));
    st.max_rpm = (rev_max > 1000) ? rev_max : 8500;

    const uint8_t gear_byte = read_le<uint8_t>(b, 0x90, 0);
    const int g = gear_byte & 0x0F;
    if (g == 0) st.gear = "R";
    else if (g >= 1 && g <= 9) st.gear = std::to_string(g);
    else st.gear = "N";

    st.fuel = std::max(0.0, static_cast<double>(read_f32_safe(b, 0x44, 0.0f)));
    st.led_pct = (st.max_rpm > 0) ? std::clamp(static_cast<int>(std::lround((static_cast<double>(st.rpm) / st.max_rpm) * 100.0)), 0, 100) : 0;
    st.fuel_cap = std::max(1.0, static_cast<double>(read_le<float>(b, 0x48, 100.0f)));
    st.tyre_fl = static_cast<double>(read_le<float>(b, 0x60, 75.0f));
    st.tyre_fr = static_cast<double>(read_le<float>(b, 0x64, 75.0f));
    st.tyre_rl = static_cast<double>(read_le<float>(b, 0x68, 75.0f));
    st.tyre_rr = static_cast<double>(read_le<float>(b, 0x6C, 75.0f));

    st.lap = static_cast<int>(read_le<int16_t>(b, 0x74, 1));
    st.best_lap = static_cast<double>(read_le<int32_t>(b, 0x78, 0)) / 1000.0;
    st.last_lap = static_cast<double>(read_le<int32_t>(b, 0x7C, 0)) / 1000.0;
    st.pos = static_cast<int>(read_le<int16_t>(b, 0x84, 1));
    st.throttle = static_cast<double>(read_le<uint8_t>(b, 0x91, 0)) / 255.0;
    st.brake = static_cast<double>(read_le<uint8_t>(b, 0x92, 0)) / 255.0;
}

void ConsoleBridge::handle_ea_f1(std::span<const uint8_t> b, DashState& st) {
    if (b.size() < 29) return;
    const uint16_t fmt = read_le<uint16_t>(b, 0, 0);
    const uint8_t pkt_id = read_le<uint8_t>(b, 6, 255);
    const uint8_t player_idx = read_le<uint8_t>(b, 27, 0);
    if (player_idx >= 22) return;

    st.sim = "F1 " + std::to_string(fmt) + " (Console)";
    const std::size_t hdr = 29;
    if (pkt_id == 6 && b.size() >= hdr + static_cast<std::size_t>(player_idx + 1) * 60) {
        const std::size_t off = hdr + static_cast<std::size_t>(player_idx) * 60;
        st.speed = static_cast<int>(read_le<uint16_t>(b, off + 0, 0));
        st.throttle = static_cast<double>(read_le<float>(b, off + 2, 0.0f));
        st.brake = static_cast<double>(read_le<float>(b, off + 10, 0.0f));
        const int8_t g = read_le<int8_t>(b, off + 15, 0);
        st.gear = (g < 0) ? "R" : (g == 0 ? "N" : std::to_string(g));
        st.rpm = static_cast<int>(read_le<uint16_t>(b, off + 16, 0));
        st.drs = static_cast<int>(read_le<uint8_t>(b, off + 18, 0));
        st.led_pct = static_cast<int>(read_le<uint8_t>(b, off + 19, 0));
        st.brake_rl = static_cast<double>(read_le<uint16_t>(b, off + 22, 0));
        st.brake_rr = static_cast<double>(read_le<uint16_t>(b, off + 24, 0));
        st.brake_fl = static_cast<double>(read_le<uint16_t>(b, off + 26, 0));
        st.brake_fr = static_cast<double>(read_le<uint16_t>(b, off + 28, 0));
        st.tyre_rl  = static_cast<double>(read_le<uint8_t>(b, off + 30, 75));
        st.tyre_rr  = static_cast<double>(read_le<uint8_t>(b, off + 31, 75));
        st.tyre_fl  = static_cast<double>(read_le<uint8_t>(b, off + 32, 75));
        st.tyre_fr  = static_cast<double>(read_le<uint8_t>(b, off + 33, 75));
        st.engine_temp = static_cast<int>(read_le<uint16_t>(b, off + 38, 90));
    } else if (pkt_id == 2 && b.size() >= hdr + static_cast<std::size_t>(player_idx + 1) * 50) {
        const std::size_t off = hdr + static_cast<std::size_t>(player_idx) * 50;
        st.last_lap = static_cast<double>(read_le<uint32_t>(b, off + 0, 0)) / 1000.0;
        st.cur_lap  = static_cast<double>(read_le<uint32_t>(b, off + 4, 0)) / 1000.0;
        st.pos = static_cast<int>(read_le<uint8_t>(b, off + 30, 1));
        st.lap = static_cast<int>(read_le<uint8_t>(b, off + 31, 1));
    }
}

void ConsoleBridge::handle_forza(std::span<const uint8_t> b, DashState& st) {
    if (b.size() < 311) return;
    st.sim = "Forza (Console)";
    st.max_rpm = std::clamp(static_cast<int>(std::lround(read_f32_safe(b, 8, 8500.0f))), 1000, 25000);
    st.rpm     = std::clamp(static_cast<int>(std::lround(read_f32_safe(b, 16, 0.0f))), 0, 25000);
    st.led_pct = (st.max_rpm > 0) ? std::clamp(static_cast<int>(std::lround((static_cast<double>(st.rpm) / st.max_rpm) * 100.0)), 0, 100) : 0;
    st.speed   = std::clamp(static_cast<int>(std::lround(read_f32_safe(b, 244, 0.0f) * 3.6f)), 0, 550);
    st.tyre_fl = (static_cast<double>(read_le<float>(b, 256, 167.0f)) - 32.0) * 5.0 / 9.0;
    st.tyre_fr = (static_cast<double>(read_le<float>(b, 260, 167.0f)) - 32.0) * 5.0 / 9.0;
    st.tyre_rl = (static_cast<double>(read_le<float>(b, 264, 167.0f)) - 32.0) * 5.0 / 9.0;
    st.tyre_rr = (static_cast<double>(read_le<float>(b, 268, 167.0f)) - 32.0) * 5.0 / 9.0;
    st.fuel    = static_cast<double>(read_le<float>(b, 276, 0.0f)) * 100.0;
    st.cur_lap = static_cast<double>(read_le<float>(b, 292, 0.0f));
    st.best_lap = static_cast<double>(read_le<float>(b, 284, 0.0f));
    st.last_lap = static_cast<double>(read_le<float>(b, 288, 0.0f));
    st.lap     = static_cast<int>(read_le<uint16_t>(b, 300, 0)) + 1;
    st.pos     = static_cast<int>(read_le<uint8_t>(b, 302, 1));
    const uint8_t g = read_le<uint8_t>(b, 307, 0);
    st.gear = (g == 0) ? "R" : (g >= 1 && g <= 10 ? std::to_string(g) : "N");
}

void ConsoleBridge::process_packet(std::span<const uint8_t> packet,
                                   const UdpSocket& out_sock,
                                   const std::string& ip_display,
                                   uint16_t porta_display,
                                   DashState& dash_state,
                                   std::mutex& dash_mtx,
                                   MultiProtocolRouter& router) {
    if (packet.empty()) return;
    ++frame_id_;

    DashState snap{};
    {
        std::lock_guard<std::mutex> lk(dash_mtx);
        if (packet.size() == 296) {
            handle_gt7(packet, dash_state);
        } else if (packet.size() >= 29 && (read_le<uint16_t>(packet, 0, 0) >= 2022 && read_le<uint16_t>(packet, 0, 0) <= 2027)) {
            handle_ea_f1(packet, dash_state);
        } else if (packet.size() >= 311) {
            handle_forza(packet, dash_state);
        } else {
            return;
        }

        const double now_s = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
        dash_state.last_ts = now_s;
        dash_state.packets++;
        ++hz_counter_;
        if (hz_timer_ <= 0.0) hz_timer_ = now_s;
        if ((now_s - hz_timer_) >= 1.0) {
            dash_state.hz = static_cast<double>(hz_counter_) / (now_s - hz_timer_);
            hz_counter_ = 0;
            hz_timer_ = now_s;
        }
        snap = dash_state;
    }

    router.send_frame(out_sock, ip_display, porta_display, snap, {});
}

} // namespace osw
