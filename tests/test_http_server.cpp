#include <gtest/gtest.h>
#include "web/http_server.hpp"
#include <array>
#include <chrono>
#include <cstring>
#include <thread>

#ifdef _WIN32
  #include <winsock2.h>
#else
  #include <arpa/inet.h>
  #include <sys/socket.h>
  #include <unistd.h>
#endif

using namespace telemetry;
using namespace telemetry::web;

TEST(HttpServerSecurityTest, BlocksPathTraversalAttempts) {
    EXPECT_TRUE(HttpTelemetryServer::resolve_safe_web_path("web", "/../../etc/passwd").empty());
    EXPECT_TRUE(HttpTelemetryServer::resolve_safe_web_path("web", "/..\\windows\\win.ini").empty());
    EXPECT_FALSE(HttpTelemetryServer::resolve_safe_web_path("web", "/livedash.html").empty());
    EXPECT_FALSE(HttpTelemetryServer::resolve_safe_web_path("web", "/studio").empty());
}

TEST(HttpServerTest, ServesLiveTelemetryJsonOverHttp) {
    constexpr uint16_t test_port = 18088;
    HttpTelemetryServer server(test_port, "web");
    ASSERT_TRUE(server.start());

    TelemetryFrame frame{};
    frame.speed_kmh = 275.0f;
    frame.rpm = 11200.0f;
    frame.gear = 6;
    frame.drs_active = true;
    server.update_telemetry(frame, "ACC_Test");

    std::this_thread::sleep_for(std::chrono::milliseconds(30));

    const int sock = static_cast<int>(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    ASSERT_GE(sock, 0);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(test_port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ASSERT_EQ(connect(sock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)), 0);

    const char* req = "GET /api/telemetry HTTP/1.1\r\nHost: localhost\r\n\r\n";
    send(sock, req, static_cast<int>(std::strlen(req)), 0);

    std::string response;
    std::array<char, 2048> buf{};
    while (true) {
        const auto n = recv(sock, buf.data(), static_cast<int>(buf.size()), 0);
        if (n <= 0) break;
        response.append(buf.data(), static_cast<std::size_t>(n));
    }

#ifdef _WIN32
    closesocket(sock);
#else
    ::close(sock);
#endif

    server.stop();

    EXPECT_NE(response.find("200 OK"), std::string::npos);
    EXPECT_NE(response.find("\"speed\":275"), std::string::npos);
    EXPECT_NE(response.find("\"gear\":\"6\""), std::string::npos);
    EXPECT_NE(response.find("\"drs\":1"), std::string::npos);
}
