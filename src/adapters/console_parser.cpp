#include "adapters/console_parser.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace telemetry::adapters {

namespace {

inline uint32_t rotl32(uint32_t v, int c) noexcept {
    return (v << c) | (v >> (32 - c));
}

inline uint32_t rd_u32_le(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

inline int32_t rd_i32_le(const uint8_t* p) noexcept {
    return static_cast<int32_t>(rd_u32_le(p));
}

inline uint16_t rd_u16_le(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline int16_t rd_i16_le(const uint8_t* p) noexcept {
    return static_cast<int16_t>(rd_u16_le(p));
}

inline float rd_f32_le(const uint8_t* p) noexcept {
    const uint32_t u = rd_u32_le(p);
    float f = 0.0f;
    std::memcpy(&f, &u, sizeof(float));
    return std::isfinite(f) ? f : 0.0f;
}

} // namespace

void ConsoleTelemetryParser::salsa20_gt7_crypt(const uint8_t* in, uint8_t* out, std::size_t len) noexcept {
    if (in == nullptr || out == nullptr || len < 0x44) {
        return;
    }

    static constexpr char kKey[32] = {
        'S','i','m','u','l','a','t','o','r',' ','I','n','t','e','r','f',
        'a','c','e',' ','P','a','c','k','e','t',' ','G','T','7',' ','v'
    };

    const uint32_t iv1 = rd_u32_le(in + 0x40);
    const uint32_t iv2 = iv1 ^ 0xDEADBEAFu;

    uint32_t st[16] = {
        0x61707865u,
        rd_u32_le(reinterpret_cast<const uint8_t*>(kKey + 0)),
        rd_u32_le(reinterpret_cast<const uint8_t*>(kKey + 4)),
        rd_u32_le(reinterpret_cast<const uint8_t*>(kKey + 8)),
        rd_u32_le(reinterpret_cast<const uint8_t*>(kKey + 12)),
        0x3320646Eu, iv2, iv1, 0u, 0u, 0x79622D32u,
        rd_u32_le(reinterpret_cast<const uint8_t*>(kKey + 16)),
        rd_u32_le(reinterpret_cast<const uint8_t*>(kKey + 20)),
        rd_u32_le(reinterpret_cast<const uint8_t*>(kKey + 24)),
        rd_u32_le(reinterpret_cast<const uint8_t*>(kKey + 28)),
        0x6B206574u
    };

    for (std::size_t off = 0; off < len; off += 64) {
        uint32_t x[16];
        std::memcpy(x, st, sizeof(x));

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

        uint8_t ks[64];
        for (int i = 0; i < 16; ++i) {
            const uint32_t w = x[i] + st[i];
            ks[i * 4 + 0] = static_cast<uint8_t>(w & 0xFFu);
            ks[i * 4 + 1] = static_cast<uint8_t>((w >> 8) & 0xFFu);
            ks[i * 4 + 2] = static_cast<uint8_t>((w >> 16) & 0xFFu);
            ks[i * 4 + 3] = static_cast<uint8_t>((w >> 24) & 0xFFu);
        }

        const std::size_t chunk = std::min<std::size_t>(64, len - off);
        for (std::size_t j = 0; j < chunk; ++j) {
            out[off + j] = in[off + j] ^ ks[j];
        }
        if (++st[8] == 0) {
            ++st[9];
        }
    }
    std::memcpy(out + 0x40, in + 0x40, 4);
}

std::optional<TelemetryFrame> ConsoleTelemetryParser::parse(
    const uint8_t* data,
    std::size_t size,
    ConsoleProtocolHint hint) {
    if (data == nullptr || size < 24) {
        return std::nullopt;
    }

    // 1. Gran Turismo 7 (PlayStation 4/5 - 296 byte cifrati Salsa20)
    if (hint == ConsoleProtocolHint::Gt7PlayStation || size == 296) {
        if (size >= 296) {
            std::array<uint8_t, 296> dec{};
            salsa20_gt7_crypt(data, dec.data(), 296);
            if (rd_u32_le(dec.data()) == 0x47375330u) {
                TelemetryFrame f{};
                f.rpm = std::max(0.0f, rd_f32_le(dec.data() + 0x3C));
                f.fuel_liters = std::max(0.0f, rd_f32_le(dec.data() + 0x44));
                f.speed_kmh = std::max(0.0f, rd_f32_le(dec.data() + 0x4C) * 3.6f);
                f.tyre_temp_c[0] = rd_f32_le(dec.data() + 0x60);
                f.tyre_temp_c[1] = rd_f32_le(dec.data() + 0x64);
                f.tyre_temp_c[2] = rd_f32_le(dec.data() + 0x68);
                f.tyre_temp_c[3] = rd_f32_le(dec.data() + 0x6C);
                f.lap_number = static_cast<uint16_t>(std::max<int>(1, rd_i16_le(dec.data() + 0x74)));
                f.best_lap_ms = static_cast<uint32_t>(std::max(0, rd_i32_le(dec.data() + 0x78)));
                f.last_lap_ms = static_cast<uint32_t>(std::max(0, rd_i32_le(dec.data() + 0x7C)));
                f.position = static_cast<uint8_t>(std::clamp<int>(rd_i16_le(dec.data() + 0x84), 1, 255));

                const uint16_t rev_max = rd_u16_le(dec.data() + 0x8A);
                f.max_rpm = (rev_max > 1500) ? static_cast<float>(rev_max) : 8500.0f;

                const uint8_t gbyte = dec[0x90] & 0x0Fu;
                f.gear = (gbyte == 0) ? -1 : ((gbyte == 15) ? 0 : static_cast<int8_t>(gbyte));
                f.throttle = dec[0x91] / 255.0f;
                f.brake = dec[0x92] / 255.0f;
                f.clutch = std::clamp(rd_f32_le(dec.data() + 0xF4), 0.0f, 1.0f);

                const uint8_t gt7_flags = dec[0x8E];
                if (gt7_flags & (1u << 2)) f.flag = FiaFlag::Yellow;
                else if (gt7_flags & (1u << 3)) f.flag = FiaFlag::Blue;
                else if (gt7_flags & (1u << 4)) f.flag = FiaFlag::Red;
                else f.flag = FiaFlag::Green;

                detected_sim_ = "GT7 (PS4/PS5)";
                return f;
            }
        }
    }

    // 2. Forza Motorsport / Horizon (Xbox Series X|S / One)
    if (hint == ConsoleProtocolHint::ForzaXbox || size == 311 || size == 324 || size == 331) {
        const int32_t is_race_on = rd_i32_le(data + 0);
        const float f_max_rpm = rd_f32_le(data + 8);
        const float f_rpm = rd_f32_le(data + 16);
        if ((is_race_on == 0 || is_race_on == 1) &&
            f_max_rpm >= 1000.0f && f_max_rpm <= 25000.0f &&
            f_rpm >= 0.0f && f_rpm <= 25000.0f) {
            TelemetryFrame f{};
            f.max_rpm = std::max(2000.0f, f_max_rpm);
            f.rpm = (is_race_on == 1) ? f_rpm : 0.0f;
            if (size >= 324) {
                constexpr std::size_t off = 232;
                f.speed_kmh = (is_race_on == 1) ? std::max(0.0f, rd_f32_le(data + off + 12) * 3.6f) : 0.0f;
                f.tyre_temp_c[0] = (rd_f32_le(data + off + 24) - 32.0f) * (5.0f / 9.0f);
                f.tyre_temp_c[1] = (rd_f32_le(data + off + 28) - 32.0f) * (5.0f / 9.0f);
                f.tyre_temp_c[2] = (rd_f32_le(data + off + 32) - 32.0f) * (5.0f / 9.0f);
                f.tyre_temp_c[3] = (rd_f32_le(data + off + 36) - 32.0f) * (5.0f / 9.0f);
                f.fuel_liters = std::clamp(rd_f32_le(data + off + 44), 0.0f, 1.0f) * 60.0f;
                f.best_lap_ms = static_cast<uint32_t>(std::max(0.0f, rd_f32_le(data + off + 52) * 1000.0f));
                f.last_lap_ms = static_cast<uint32_t>(std::max(0.0f, rd_f32_le(data + off + 56) * 1000.0f));
                f.current_lap_ms = static_cast<uint32_t>(std::max(0.0f, rd_f32_le(data + off + 60) * 1000.0f));
                f.lap_number = static_cast<uint16_t>(rd_u16_le(data + off + 68) + 1);
                f.position = std::max<uint8_t>(1, data[off + 70]);
                f.throttle = data[off + 71] / 255.0f;
                f.brake = data[off + 72] / 255.0f;
                f.clutch = data[off + 73] / 255.0f;
                const uint8_t graw = data[off + 75];
                f.gear = (graw == 0) ? -1 : ((graw >= 11) ? 0 : static_cast<int8_t>(graw));
            }
            detected_sim_ = "Forza (Xbox)";
            return f;
        }
    }

    // 3. F1 2023 / 2024 / 2025 Console UDP
    if (hint == ConsoleProtocolHint::F1Console || size >= 1200) {
        const uint16_t fmt = rd_u16_le(data + 0);
        if (fmt == 2023 || fmt == 2024 || fmt == 2025) {
            constexpr std::size_t hdr_sz = 29;
            const uint8_t pkt_id = data[6];
            const uint8_t player_idx = data[27];
            if (player_idx < 22) {
                const auto p_idx = static_cast<std::size_t>(player_idx);
                if (pkt_id == 6 && size >= hdr_sz + (p_idx + 1) * 60) {
                    const uint8_t* c = data + hdr_sz + p_idx * 60;
                    f1_speed_kmh_ = static_cast<float>(rd_u16_le(c + 0));
                    f1_throttle_  = rd_f32_le(c + 2);
                    f1_brake_     = rd_f32_le(c + 10);
                    f1_clutch_    = rd_f32_le(c + 14);
                    const int8_t g = static_cast<int8_t>(c[18]);
                    f1_gear_      = (g < 0) ? -1 : g;
                    f1_rpm_       = static_cast<float>(rd_u16_le(c + 19));
                    f1_drs_       = (c[21] != 0);
                    f1_tyre_temp_[2] = static_cast<float>(c[31]);
                    f1_tyre_temp_[3] = static_cast<float>(c[32]);
                    f1_tyre_temp_[0] = static_cast<float>(c[33]);
                    f1_tyre_temp_[1] = static_cast<float>(c[34]);
                } else if (pkt_id == 7 && size >= hdr_sz + (p_idx + 1) * 55) {
                    const uint8_t* s = data + hdr_sz + p_idx * 55;
                    f1_tc_        = s[0];
                    f1_abs_       = s[1];
                    f1_brake_bias_ = static_cast<float>(s[4]);
                    f1_fuel_      = rd_f32_le(s + 5);
                    f1_fuel_cap_  = std::max(1.0f, rd_f32_le(s + 9));
                    const uint16_t mr = rd_u16_le(s + 17);
                    if (mr > 2000) f1_max_rpm_ = static_cast<float>(mr);
                    const int8_t fl = static_cast<int8_t>(s[36]);
                    f1_flag_      = (fl == 3) ? 1 : ((fl == 2) ? 2 : ((fl == 4) ? 3 : 0));
                    const float ers_j = rd_f32_le(s + 37);
                    f1_ers_pct_   = std::clamp((ers_j / 4000000.0f) * 100.0f, 0.0f, 100.0f);
                    f1_ers_active_ = (s[41] >= 2);
                }

                TelemetryFrame f{};
                f.rpm = f1_rpm_;
                f.max_rpm = f1_max_rpm_;
                f.speed_kmh = f1_speed_kmh_;
                f.gear = f1_gear_;
                f.throttle = f1_throttle_;
                f.brake = f1_brake_;
                f.clutch = f1_clutch_;
                f.drs_active = f1_drs_;
                f.tc = f1_tc_;
                f.abs = f1_abs_;
                f.brake_bias = f1_brake_bias_;
                f.fuel_liters = f1_fuel_;
                f.ers_pct = f1_ers_pct_;
                f.ers_active = f1_ers_active_;
                f.flag = (f1_flag_ == 1) ? FiaFlag::Yellow :
                         ((f1_flag_ == 2) ? FiaFlag::Blue :
                         ((f1_flag_ == 3) ? FiaFlag::Red : FiaFlag::Green));
                for (int i = 0; i < 4; ++i) {
                    f.tyre_temp_c[i] = f1_tyre_temp_[i];
                    f.tyre_wear_pct[i] = f1_tyre_wear_[i];
                }
                detected_sim_ = "F1 Console (" + std::to_string(fmt) + ")";
                return f;
            }
        }
    }

    return std::nullopt;
}

} // namespace telemetry::adapters
