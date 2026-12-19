#include <gtest/gtest.h>
#include "adapters/udp_parser.hpp"
#include <array>

TEST(UdpParserTest, RejectsTruncatedPacket) {
    std::array<std::byte, 4> short_buffer{};
    auto result = telemetry::adapters::parse_udp_packet(short_buffer);
    EXPECT_FALSE(result.has_value());
}

TEST(UdpParserTest, RejectsInvalidHeader) {
    std::array<std::byte, 64> bad_buffer{};
    bad_buffer[0] = std::byte{0xFF};
    auto result = telemetry::adapters::parse_udp_packet(bad_buffer);
    EXPECT_FALSE(result.has_value());
}
