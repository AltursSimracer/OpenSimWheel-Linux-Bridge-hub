#include <gtest/gtest.h>
#include "device/pxn/pxn_gt_one_protocol.hpp"

using namespace telemetry;
using namespace telemetry::device::pxn;

TEST(PxnProtocolTest, SimHubModePacketMatchesHardwareSpec) {
    const auto enable_pkt = PxnGtOneProtocol::make_simhub_mode_packet(true);
    EXPECT_EQ(enable_pkt[0], 0x01);
    EXPECT_EQ(enable_pkt[1], 0x13);
    EXPECT_EQ(enable_pkt[2], 0x04);
    EXPECT_EQ(enable_pkt[6], 0x01);

    const auto disable_pkt = PxnGtOneProtocol::make_simhub_mode_packet(false);
    EXPECT_EQ(disable_pkt[6], 0x00);
}

TEST(PxnProtocolTest, RpmBarUsesGreenYellowRedSequence) {
    TelemetryFrame frame{};
    frame.led_pct = 80; // Accende ~13 LED su 15 (copre tutti e tre i settori)

    const auto reports = PxnGtOneProtocol::encode_telemetry(frame, 0, 100);
    // Settore 1 (LED 0 -> offset 4): VERDE
    EXPECT_EQ(reports.rpm_bar[4], 0x00);
    EXPECT_EQ(reports.rpm_bar[5], 0xD0);
    EXPECT_EQ(reports.rpm_bar[6], 0x20);

    // Settore 2 (LED 5 -> offset 4 + 15 = 19): GIALLO / AMBRA
    EXPECT_EQ(reports.rpm_bar[19], 0xFF);
    EXPECT_EQ(reports.rpm_bar[20], 0xA0);
    EXPECT_EQ(reports.rpm_bar[21], 0x00);

    // Settore 3 (LED 10 -> offset 4 + 30 = 34): ROSSO
    EXPECT_EQ(reports.rpm_bar[34], 0xFF);
    EXPECT_EQ(reports.rpm_bar[35], 0x00);
    EXPECT_EQ(reports.rpm_bar[36], 0x00);
}

TEST(PxnProtocolTest, YellowFlagSetsYellowButtonAndEdgeLeds) {
    TelemetryFrame frame{};
    frame.flag = FiaFlag::Yellow;

    const auto reports = PxnGtOneProtocol::encode_telemetry(frame, 0, 0);
    EXPECT_EQ(reports.rpm_bar[4], 0xFF);
    EXPECT_EQ(reports.rpm_bar[5], 0xB0);
    EXPECT_EQ(reports.rpm_bar[6], 0x00);

    EXPECT_EQ(reports.button_color.r, 0xFF);
    EXPECT_EQ(reports.button_color.g, 0xA0);
    EXPECT_EQ(reports.button_color.b, 0x00);
}

TEST(PxnProtocolTest, DrsActiveKeepsSteadyWhiteButtons) {
    TelemetryFrame frame{};
    frame.drs_active = true;

    const auto reports = PxnGtOneProtocol::encode_telemetry(frame, 0, 0);
    EXPECT_EQ(reports.button_color.r, 0xFF);
    EXPECT_EQ(reports.button_color.g, 0xFF);
    EXPECT_EQ(reports.button_color.b, 0xFF);
}
