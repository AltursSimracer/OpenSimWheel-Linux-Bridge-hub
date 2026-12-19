/*
 * OpenSimWheel HUB 2 - Telemetry & Direct Drive Control Suite
 * Copyright (C) 2026 AltursSimracer
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://gnu.org>.
 */

#include "ui/qr_generator.hpp"
#include <algorithm>
#include <array>
#include <cstring>

#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <winsock2.h>
  #include <ws2tcpip.h>
#else
  #include <arpa/inet.h>
  #include <ifaddrs.h>
  #include <netinet/in.h>
#endif

namespace telemetry::ui {

namespace {

// Tabella polinomi GF(256) per Reed-Solomon
uint8_t gf_mul(uint8_t x, uint8_t y) noexcept {
    uint8_t r = 0;
    while (y > 0) {
        if (y & 1U) r ^= x;
        x = static_cast<uint8_t>((x << 1U) ^ ((x & 0x80U) ? 0x11DU : 0U));
        y >>= 1U;
    }
    return r;
}

std::vector<uint8_t> rs_generator(int degree) {
    std::vector<uint8_t> poly{1};
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        std::vector<uint8_t> next(poly.size() + 1, 0);
        for (std::size_t j = 0; j < poly.size(); ++j) {
            next[j] ^= poly[j];
            next[j + 1] ^= gf_mul(poly[j], root);
        }
        poly = std::move(next);
        root = gf_mul(root, 2);
    }
    return poly;
}

std::vector<uint8_t> rs_remainder(const std::vector<uint8_t>& data, int ecc_len) {
    const auto gen = rs_generator(ecc_len);
    std::vector<uint8_t> rem(static_cast<std::size_t>(ecc_len), 0);
    for (uint8_t b : data) {
        const uint8_t factor = b ^ rem[0];
        rem.erase(rem.begin());
        rem.push_back(0);
        for (int i = 0; i < ecc_len; ++i) {
            rem[static_cast<std::size_t>(i)] ^= gf_mul(gen[static_cast<std::size_t>(i + 1)], factor);
        }
    }
    return rem;
}

} // namespace

bool QrMatrix::module_at(int x, int y) const noexcept {
    if (x < 0 || y < 0 || x >= size_ || y >= size_) {
        return false;
    }
    return modules_[static_cast<std::size_t>(y * size_ + x)] != 0;
}

QrMatrix QrMatrix::encode(std::string_view text) {
    // Versione 3-L (29x29 moduli): fino a 53 byte di URL (es. "http://192.168.1")
    constexpr int version = 3;
    constexpr int sz = version * 4 + 17; // 29
    constexpr int data_codewords = 55;
    constexpr int ecc_codewords = 15;

    if (text.size() > 52) {
        text = text.substr(0, 52);
    }

    // 1. Codifica bitstream in Byte Mode (0100) + lunghezza 8 bit
    std::vector<uint8_t> bits;
    auto push_bits = [&](uint32_t val, int count) {
        for (int i = count - 1; i >= 0; --i) {
            bits.push_back(static_cast<uint8_t>((val >> i) & 1U));
        }
    };

    push_bits(0b0100, 4);
    push_bits(static_cast<uint32_t>(text.size()), 8);
    for (unsigned char ch : text) {
        push_bits(ch, 8);
    }
    push_bits(0, std::min(4, data_codewords * 8 - static_cast<int>(bits.size())));
    while (bits.size() % 8 != 0) {
        bits.push_back(0);
    }

    std::vector<uint8_t> codewords;
    for (std::size_t i = 0; i < bits.size(); i += 8) {
        uint8_t byte = 0;
        for (int b = 0; b < 8; ++b) {
            byte = static_cast<uint8_t>((byte << 1U) | bits[i + static_cast<std::size_t>(b)]);
        }
        codewords.push_back(byte);
    }

    constexpr std::array<uint8_t, 2> pad_bytes{0xEC, 0x11};
    std::size_t pad_idx = 0;
    while (codewords.size() < data_codewords) {
        codewords.push_back(pad_bytes[pad_idx++ % 2]);
    }

    const auto ecc = rs_remainder(codewords, ecc_codewords);
    codewords.insert(codewords.end(), ecc.begin(), ecc.end());

    // 2. Costruzione matrice 29x29 con Finder Patterns, Alignment Pattern (22,22) e Timing
    QrMatrix qr;
    qr.size_ = sz;
    qr.modules_.assign(sz * sz, 0);
    std::vector<uint8_t> is_function(sz * sz, 0);

    auto set_func = [&](int x, int y, bool dark) {
        if (x >= 0 && y >= 0 && x < sz && y < sz) {
            const auto idx = static_cast<std::size_t>(y * sz + x);
            qr.modules_[idx] = dark ? 1 : 0;
            is_function[idx] = 1;
        }
    };

    auto draw_finder = [&](int cx, int cy) {
        for (int dy = -4; dy <= 4; ++dy) {
            for (int dx = -4; dx <= 4; ++dx) {
                const int dist = std::max(std::abs(dx), std::abs(dy));
                set_func(cx + dx, cy + dy, dist != 2 && dist != 4);
            }
        }
    };

    draw_finder(3, 3);
    draw_finder(sz - 4, 3);
    draw_finder(3, sz - 4);

    // Alignment pattern Version 3 at (22, 22)
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            const int dist = std::max(std::abs(dx), std::abs(dy));
            set_func(22 + dx, 22 + dy, dist != 1);
        }
    }

    for (int i = 8; i < sz - 8; ++i) {
        set_func(i, 6, (i % 2) == 0);
        set_func(6, i, (i % 2) == 0);
    }

    // Riserva area format info (Mask 0, ECC L -> 111011111000100 = 0x77C4)
    for (int i = 0; i <= 8; ++i) {
        if (i != 6) {
            set_func(8, i, false);
            set_func(i, 8, false);
        }
    }
    for (int i = 0; i < 8; ++i) {
        set_func(sz - 1 - i, 8, false);
        set_func(8, sz - 1 - i, false);
    }
    set_func(8, sz - 8, true);

    // 3. Posizionamento bit dati con Mask 0 ((x + y) % 2 == 0)
    std::size_t bit_idx = 0;
    const std::size_t total_bits = codewords.size() * 8;
    int dir = -1;
    for (int right = sz - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < sz; ++vert) {
            const int y = (dir == -1) ? (sz - 1 - vert) : vert;
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                const auto idx = static_cast<std::size_t>(y * sz + x);
                if (!is_function[idx]) {
                    bool dark = false;
                    if (bit_idx < total_bits) {
                        const uint8_t cw = codewords[bit_idx / 8];
                        dark = ((cw >> (7 - (bit_idx % 8))) & 1U) != 0;
                        ++bit_idx;
                    }
                    if (((x + y) % 2) == 0) {
                        dark = !dark;
                    }
                    qr.modules_[idx] = dark ? 1 : 0;
                }
            }
        }
        dir = -dir;
    }

    // 4. Scrittura Format Info (ECC L + Mask 0 = 0x77C4)
    constexpr uint32_t fmt = 0x77C4U;
    for (int i = 0; i <= 5; ++i) set_func(8, i, ((fmt >> i) & 1U) != 0);
    set_func(8, 7, ((fmt >> 6) & 1U) != 0);
    set_func(8, 8, ((fmt >> 7) & 1U) != 0);
    set_func(7, 8, ((fmt >> 8) & 1U) != 0);
    for (int i = 9; i < 15; ++i) set_func(14 - i, 8, ((fmt >> i) & 1U) != 0);

    for (int i = 0; i < 8; ++i) set_func(sz - 1 - i, 8, ((fmt >> i) & 1U) != 0);
    for (int i = 8; i < 15; ++i) set_func(8, sz - 15 + i, ((fmt >> i) & 1U) != 0);

    return qr;
}

std::string detect_local_lan_ip() {
#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
    return "127.0.0.1";
#else
    ifaddrs* ifaddr = nullptr;
    if (getifaddrs(&ifaddr) != 0 || ifaddr == nullptr) {
        return "127.0.0.1";
    }

    std::string fallback = "127.0.0.1";
    for (ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
        if (ifa->ifa_addr == nullptr || ifa->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        const auto* sa = reinterpret_cast<const sockaddr_in*>(ifa->ifa_addr);
        char buf[INET_ADDRSTRLEN]{};
        if (inet_ntop(AF_INET, &sa->sin_addr, buf, sizeof(buf)) != nullptr) {
            std::string ip(buf);
            if (ip.rfind("192.168.", 0) == 0 || ip.rfind("10.", 0) == 0 || ip.rfind("172.", 0) == 0) {
                freeifaddrs(ifaddr);
                return ip;
            }
            if (ip != "127.0.0.1") {
                fallback = ip;
            }
        }
    }
    freeifaddrs(ifaddr);
    return fallback;
#endif
}


std::string detect_wired_lan_ip() {
#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
    return "";
#else
    ifaddrs* ifaddr = nullptr;
    if (getifaddrs(&ifaddr) != 0 || ifaddr == nullptr) return "";
    std::string found;
    for (ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
        if (ifa->ifa_addr == nullptr || ifa->ifa_addr->sa_family != AF_INET || ifa->ifa_name == nullptr) continue;
        std::string_view name(ifa->ifa_name);
        if (name.starts_with("en") || name.starts_with("eth")) {
            char buf[INET_ADDRSTRLEN]{};
            const auto* sa = reinterpret_cast<const sockaddr_in*>(ifa->ifa_addr);
            if (inet_ntop(AF_INET, &sa->sin_addr, buf, sizeof(buf)) != nullptr) {
                found = buf;
                break;
            }
        }
    }
    freeifaddrs(ifaddr);
    return found;
#endif
}

std::string detect_wifi_wlan_ip() {
#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
    return "";
#else
    ifaddrs* ifaddr = nullptr;
    if (getifaddrs(&ifaddr) != 0 || ifaddr == nullptr) return "";
    std::string found;
    for (ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
        if (ifa->ifa_addr == nullptr || ifa->ifa_addr->sa_family != AF_INET || ifa->ifa_name == nullptr) continue;
        std::string_view name(ifa->ifa_name);
        if (name.starts_with("wl")) {
            char buf[INET_ADDRSTRLEN]{};
            const auto* sa = reinterpret_cast<const sockaddr_in*>(ifa->ifa_addr);
            if (inet_ntop(AF_INET, &sa->sin_addr, buf, sizeof(buf)) != nullptr) {
                found = buf;
                break;
            }
        }
    }
    freeifaddrs(ifaddr);
    return found;
#endif
}
} // namespace telemetry::ui
