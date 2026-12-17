#include <gtest/gtest.h>
#include "adapters/udp_source.hpp"
#include <array>
#include <cstring>

#ifdef _WIN32
  #include <winsock2.h>
#else
  #include <arpa/inet.h>
  #include <sys/socket.h>
  #include <unistd.h>
#endif

TEST(UdpSourceTest, ReceivesAndParsesPacketOverLoopback) {
    constexpr uint16_t test_port = 54321;
    telemetry::adapters::UdpSource source(test_port);

    ASSERT_TRUE(source.connect());
    EXPECT_FALSE(source.poll().has_value());

    #pragma pack(push, 1)
    struct TestPacket {
        uint16_t magic{0x5349};
        uint32_t packet_id{101};
        float speed_ms{50.0f};
        float rpm{7200.0f};
        int8_t gear{4};
        float throttle{0.8f};
        float brake{0.0f};
    } pkt;
    #pragma pack(pop)

    const int sender = static_cast<int>(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    ASSERT_GE(sender, 0);

    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(test_port);
    dest.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    sendto(sender, reinterpret_cast<const char*>(&pkt), sizeof(pkt), 0,
           reinterpret_cast<const sockaddr*>(&dest), sizeof(dest));

#ifdef _WIN32
    closesocket(sender);
#else
    close(sender);
#endif

    const auto frame = source.poll();
    ASSERT_TRUE(frame.has_value());
    EXPECT_EQ(frame->packet_id, 101U);
    EXPECT_NEAR(frame->speed_kmh, 180.0f, 0.1f);
    EXPECT_EQ(frame->gear, 4);

    source.disconnect();
}
