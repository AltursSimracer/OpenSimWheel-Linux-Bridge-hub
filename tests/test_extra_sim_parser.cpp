#include <gtest/gtest.h>
#include "adapters/extra_sim_parser.hpp"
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
void wr_u16_le(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}
void wr_f32_le(uint8_t* p, float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, sizeof(float));
    wr_u32_le(p, u);
}
} // namespace

TEST(ExtraSimParserTest, ParsesDirtRally2AndEaWrcCodemastersPacket) {
    std::array<uint8_t, 264> pkt{};
    wr_f32_le(pkt.data() + 28, 45.0f);     // 45 m/s = 162 km/h
    wr_f32_le(pkt.data() + 116, 0.85f);    // Throttle
    wr_f32_le(pkt.data() + 132, 3.0f);     // Gear 3
    wr_f32_le(pkt.data() + 148, 700.0f);   // rad/s -> ~6684 RPM
    wr_f32_le(pkt.data() + 252, 850.0f);   // max rad/s -> ~8117 RPM

    ExtraSimParser parser;
    const auto f = parser.parse(pkt.data(), pkt.size(), ExtraSimHint::CodemastersRally);
    ASSERT_TRUE(f.has_value());
    EXPECT_EQ(parser.detected_simulator(), "Dirt Rally 2.0 / EA WRC");
    EXPECT_NEAR(f->speed_kmh, 162.0f, 0.5f);
    EXPECT_EQ(f->gear, 3);
    EXPECT_NEAR(f->rpm, 6684.5f, 5.0f);
}

TEST(ExtraSimParserTest, ParsesBeamNgOutGaugePacket) {
    std::array<uint8_t, 96> pkt{};
    pkt[10] = 4;                         // 0=R, 1=N, 2=1st, 4=3rd
    wr_f32_le(pkt.data() + 12, 30.0f);   // 108 km/h
    wr_f32_le(pkt.data() + 16, 5400.0f); // RPM
    wr_f32_le(pkt.data() + 48, 1.0f);    // Throttle

    ExtraSimParser parser;
    const auto f = parser.parse(pkt.data(), pkt.size(), ExtraSimHint::OutGauge);
    ASSERT_TRUE(f.has_value());
    EXPECT_EQ(parser.detected_simulator(), "BeamNG.drive / LFS (OutGauge)");
    EXPECT_EQ(f->gear, 3);
    EXPECT_NEAR(f->speed_kmh, 108.0f, 0.5f);
    EXPECT_NEAR(f->rpm, 5400.0f, 1.0f);
}

TEST(ExtraSimParserTest, ParsesAutomobilista2SmsUdpPacket) {
    std::array<uint8_t, 556> pkt{};
    pkt[10] = 0;                       // Packet type 0 (Telemetry)
    pkt[30] = 255;                     // Throttle 100%
    wr_f32_le(pkt.data() + 36, 60.0f); // 216 km/h
    wr_u16_le(pkt.data() + 40, 7900);  // RPM
    wr_u16_le(pkt.data() + 42, 8600);  // Max RPM
    pkt[45] = 5;                       // Gear 5

    ExtraSimParser parser;
    const auto f = parser.parse(pkt.data(), pkt.size(), ExtraSimHint::SmsUdp);
    ASSERT_TRUE(f.has_value());
    EXPECT_EQ(parser.detected_simulator(), "Automobilista 2 / pCARS2");
    EXPECT_EQ(f->gear, 5);
    EXPECT_NEAR(f->rpm, 7900.0f, 1.0f);
}

TEST(ExtraSimParserTest, ParsesEuroTruckSimulator2Packet) {
    std::array<uint8_t, 80> pkt{};
    std::memcpy(pkt.data(), "SCST", 4);
    wr_f32_le(pkt.data() + 8, 25.0f);    // 90 km/h
    wr_f32_le(pkt.data() + 12, 1450.0f); // 1450 RPM
    wr_f32_le(pkt.data() + 16, 2200.0f); // 2200 Max RPM
    wr_u32_le(pkt.data() + 20, 12);      // 12th gear

    ExtraSimParser parser;
    const auto f = parser.parse(pkt.data(), pkt.size(), ExtraSimHint::ScsTruck);
    ASSERT_TRUE(f.has_value());
    EXPECT_EQ(parser.detected_simulator(), "ETS2 / ATS (SCS Truck)");
    EXPECT_EQ(f->gear, 12);
    EXPECT_NEAR(f->speed_kmh, 90.0f, 0.5f);
}
