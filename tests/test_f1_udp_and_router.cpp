#include <gtest/gtest.h>
#include "device/network/f1_udp_protocol.hpp"
#include "device/network/f1_udp_output.hpp"
#include "core/composite_output.hpp"
#include <array>
#include <cstring>

#ifdef _WIN32
  #include <winsock2.h>
#else
  #include <arpa/inet.h>
  #include <fcntl.h>
  #include <sys/socket.h>
  #include <unistd.h>
#endif

using namespace telemetry;
using namespace telemetry::device::network;

TEST(F1UdpProtocolTest, EncodesCarTelemetryWithExactSizeAndFields) {
    TelemetryFrame frame{};
    frame.speed_kmh = 285.0f;
    frame.rpm = 11500.0f;
    frame.max_rpm = 12000.0f;
    frame.gear = 7;
    frame.drs_active = true;

    const auto pkt = F1UdpProtocol::encode_car_telemetry(frame, 10, 12.5f);
    EXPECT_EQ(sizeof(pkt), 1347U);
    EXPECT_EQ(pkt.m_header.m_packetFormat, 2020);
    EXPECT_EQ(pkt.m_header.m_packetId, 6);
    EXPECT_EQ(pkt.m_carTelemetryData.m_speed, 285);
    EXPECT_EQ(pkt.m_carTelemetryData.m_gear, 7);
    EXPECT_EQ(pkt.m_carTelemetryData.m_engineRPM, 11500);
    EXPECT_EQ(pkt.m_carTelemetryData.m_drs, 1);
}

TEST(F1UdpOutputTest, SendsPacketOverLoopbackAndCompositeRoutesIt) {
#ifdef _WIN32
    WSADATA wsa_data{};
    WSAStartup(MAKEWORD(2, 2), &wsa_data);
#endif
    constexpr uint16_t port = 54322;

    // Apriamo un socket ricevente per simulare il display/volante Wi-Fi
    const int rx = static_cast<int>(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    ASSERT_GE(rx, 0);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);
    ASSERT_EQ(bind(rx, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)), 0);

    F1UdpOutput udp_out("127.0.0.1", port, 40);
    core::CompositeOutput router;
    router.add_output(udp_out);

    TelemetryFrame frame{};
    frame.speed_kmh = 199.0f;
    frame.gear = 4;

    EXPECT_TRUE(router.send(frame));

    std::array<uint8_t, 2048> buf{};
    const auto n = recv(rx, reinterpret_cast<char*>(buf.data()), static_cast<int>(buf.size()), 0);
    EXPECT_EQ(n, 1347);

#ifdef _WIN32
    closesocket(rx);
#else
    close(rx);
#endif
    router.close();
}
