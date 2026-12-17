#include <gtest/gtest.h>
#include "adapters/console_parser.hpp"
#include <array>
#include <cstring>

using namespace telemetry::adapters;

namespace {
void wr_u32_le(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}
void wr_f32_le(uint8_t* p, float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, sizeof(float));
    wr_u32_le(p, u);
}
} // namespace

TEST(ConsoleParserTest, DecryptsAndParsesGranTurismo7Salsa20Packet) {
    std::array<uint8_t, 296> plain{};
    wr_u32_le(plain.data() + 0x00, 0x47375330u);
    wr_f32_le(plain.data() + 0x3C, 7850.0f);
    wr_f32_le(plain.data() + 0x4C, 70.0f);
    plain[0x8A] = 0x34; plain[0x8B] = 0x21;
    plain[0x90] = 0x04;
    plain[0x91] = 255;
    wr_u32_le(plain.data() + 0x40, 0x12345678u);

    std::array<uint8_t, 296> encrypted{};
    ConsoleTelemetryParser::salsa20_gt7_crypt(plain.data(), encrypted.data(), 296);

    ConsoleTelemetryParser parser;
    const auto frame = parser.parse(encrypted.data(), encrypted.size(), ConsoleProtocolHint::Gt7PlayStation);
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(parser.detected_simulator(), "GT7 (PS4/PS5)");
    EXPECT_NEAR(frame->rpm, 7850.0f, 1.0f);
    EXPECT_NEAR(frame->speed_kmh, 252.0f, 0.5f);
    EXPECT_EQ(frame->gear, 4);
    EXPECT_NEAR(frame->throttle, 1.0f, 0.01f);
}

TEST(ConsoleParserTest, ParsesForzaXboxDashPacket) {
    std::array<uint8_t, 324> pkt{};
    wr_u32_le(pkt.data() + 0, 1);
    wr_f32_le(pkt.data() + 8, 9000.0f);
    wr_f32_le(pkt.data() + 16, 6200.0f);
    wr_f32_le(pkt.data() + 232 + 12, 50.0f);
    pkt[232 + 75] = 3;

    ConsoleTelemetryParser parser;
    const auto frame = parser.parse(pkt.data(), pkt.size(), ConsoleProtocolHint::ForzaXbox);
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(parser.detected_simulator(), "Forza (Xbox)");
    EXPECT_NEAR(frame->rpm, 6200.0f, 1.0f);
    EXPECT_NEAR(frame->speed_kmh, 180.0f, 0.5f);
    EXPECT_EQ(frame->gear, 3);
}
