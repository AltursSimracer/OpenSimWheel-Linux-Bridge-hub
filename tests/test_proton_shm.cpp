#include <gtest/gtest.h>
#include "adapters/proton_shm_parser.hpp"
#include "adapters/multi_port_udp_source.hpp"
#include <array>
#include <cstring>

#ifdef _WIN32
  #include <winsock2.h>
#else
  #include <arpa/inet.h>
  #include <sys/socket.h>
  #include <unistd.h>
#endif

using namespace telemetry;
using namespace telemetry::adapters;

TEST(ProtonShmParserTest, DecodesAccPacketCorrectly) {
    std::array<std::byte, 152> raw{};
    std::memcpy(raw.data(), "ACCS", 4);
    const int32_t rpm = 7800;
    const int32_t max_rpm = 8500;
    const int32_t gear = 5; // 5 in AC/ACC = 4a marcia
    const float speed = 215.5f;
    std::memcpy(raw.data() + 4, &rpm, 4);
    std::memcpy(raw.data() + 8, &max_rpm, 4);
    std::memcpy(raw.data() + 12, &gear, 4);
    std::memcpy(raw.data() + 16, &speed, 4);

    const auto frame = ProtonShmParser::parse(raw);
    ASSERT_TRUE(frame.has_value());
    EXPECT_NEAR(frame->rpm, 7800.0f, 0.1f);
    EXPECT_EQ(frame->gear, 4);
    EXPECT_NEAR(frame->speed_kmh, 215.5f, 0.1f);
}

TEST(ProtonShmParserTest, DecodesLmuPacketCorrectly) {
    std::array<std::byte, 225> raw{};
    const int32_t gear = 6; // In LMU 6 = 6a marcia
    const double rpm = 8100.0;
    const double max_rpm = 8500.0;
    const double speed = 290.0;
    std::memcpy(raw.data(), &gear, 4);
    std::memcpy(raw.data() + 4, &rpm, 8);
    std::memcpy(raw.data() + 12, &max_rpm, 8);
    std::memcpy(raw.data() + 20, &speed, 8);

    const auto frame = ProtonShmParser::parse(raw);
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(frame->gear, 6);
    EXPECT_NEAR(frame->rpm, 8100.0f, 0.1f);
    EXPECT_NEAR(frame->speed_kmh, 290.0f, 0.1f);
}

TEST(MultiPortUdpSourceTest, AutoSniffsActiveSimulatorPort) {
#ifdef _WIN32
    WSADATA wsa_data{};
    WSAStartup(MAKEWORD(2, 2), &wsa_data);
#endif
    MultiPortUdpSource sniffer({54331, 54332});
    ASSERT_TRUE(sniffer.connect());

    std::array<std::byte, 188> ac_pkt{};
    std::memcpy(ac_pkt.data(), "ACSM", 4);
    const int32_t rpm = 6500;
    const int32_t max_rpm = 8000;
    const float speed = 150.0f;
    const int32_t gear = 4; // 3a marcia
    std::memcpy(ac_pkt.data() + 4, &rpm, 4);
    std::memcpy(ac_pkt.data() + 8, &max_rpm, 4);
    std::memcpy(ac_pkt.data() + 12, &speed, 4);
    std::memcpy(ac_pkt.data() + 16, &gear, 4);

    const int tx = static_cast<int>(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    ASSERT_GE(tx, 0);
    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(54332);
    dest.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sendto(tx, reinterpret_cast<const char*>(ac_pkt.data()), static_cast<int>(ac_pkt.size()), 0,
           reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));

#ifdef _WIN32
    closesocket(tx);
#else
    ::close(tx);
#endif

    const auto frame = sniffer.poll();
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(sniffer.active_port(), 54332);
    EXPECT_EQ(frame->gear, 3);
    sniffer.disconnect();
}
