#pragma once
#include "osw/udp_socket.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

namespace osw {
struct RemoteDaemonStatus {
    bool connected{false};
    bool running{false};
    std::string sim{"STANDBY"};
    int rpm{0};
    int max_rpm{8500};
    int speed{0};
    std::string gear{"N"};
    uint64_t packets{0};
    double hz{0.0};
};

class DaemonClient {
public:
    DaemonClient() {
        (void)sock_.bind("127.0.0.1", 0);
        sock_.set_non_blocking(true);
    }

    RemoteDaemonStatus query(const char* cmd = "STATUS") {
        RemoteDaemonStatus out{};
        if (!sock_.send_to(cmd, std::strlen(cmd), "127.0.0.1", 55001)) return out;

        char buf[512]{};
        std::string from_ip;
        uint16_t from_port = 0;
        for (int i = 0; i < 6; ++i) {
            const ssize_t n = sock_.recv_from(buf, sizeof(buf) - 1, &from_ip, &from_port);
            if (n > 0 && from_ip == "127.0.0.1" && from_port == 55001) {
                buf[n] = '\0';
                out.connected = true;
                parse_json(buf, out);
                return out;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return out;
    }

private:
    static void parse_json(const std::string& j, RemoteDaemonStatus& out) {
        auto get_int = [&](const char* k, int def) {
            auto p = j.find(k);
            if (p == std::string::npos) return def;
            p = j.find(':', p);
            return (p != std::string::npos) ? std::atoi(j.c_str() + p + 1) : def;
        };
        auto get_u64 = [&](const char* k) -> uint64_t {
            auto p = j.find(k);
            if (p == std::string::npos) return 0ULL;
            p = j.find(':', p);
            return (p != std::string::npos) ? std::strtoull(j.c_str() + p + 1, nullptr, 10) : 0ULL;
        };
        auto get_dbl = [&](const char* k) -> double {
            auto p = j.find(k);
            if (p == std::string::npos) return 0.0;
            p = j.find(':', p);
            return (p != std::string::npos) ? std::atof(j.c_str() + p + 1) : 0.0;
        };
        auto get_str = [&](const char* k, const char* def) -> std::string {
            auto p = j.find(k);
            if (p == std::string::npos) return def;
            p = j.find(':', p);
            auto q1 = (p != std::string::npos) ? j.find('"', p + 1) : std::string::npos;
            auto q2 = (q1 != std::string::npos) ? j.find('"', q1 + 1) : std::string::npos;
            return (q1 != std::string::npos && q2 != std::string::npos) ? j.substr(q1 + 1, q2 - q1 - 1) : def;
        };
        out.running = (get_int("\"running\"", 0) == 1);
        out.sim = get_str("\"sim\"", "STANDBY");
        out.rpm = get_int("\"rpm\"", 0);
        out.max_rpm = get_int("\"max_rpm\"", 8500);
        out.speed = get_int("\"speed\"", 0);
        out.gear = get_str("\"gear\"", "N");
        out.packets = get_u64("\"packets\"");
        out.hz = get_dbl("\"hz\"");
    }

    UdpSocket sock_;
};
} // namespace osw