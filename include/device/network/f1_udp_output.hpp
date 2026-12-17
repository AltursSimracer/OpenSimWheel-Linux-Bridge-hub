#pragma once
#include "device/device_output.hpp"
#include <chrono>
#include <cstdint>
#include <string>

namespace telemetry::device::network {

class F1UdpOutput : public IDeviceOutput {
public:
    F1UdpOutput(std::string target_ip, uint16_t target_port = 20777, uint16_t max_hz = 40);
    ~F1UdpOutput() override;

    F1UdpOutput(const F1UdpOutput&) = delete;
    F1UdpOutput& operator=(const F1UdpOutput&) = delete;

    [[nodiscard]] std::string_view device_name() const noexcept override;
    [[nodiscard]] bool open() override;
    void close() noexcept override;
    [[nodiscard]] bool send(const TelemetryFrame& frame) override;

    void set_target(std::string target_ip, uint16_t target_port);

private:
    std::string target_ip_;
    uint16_t target_port_{20777};
    std::chrono::milliseconds min_interval_{25}; // 40Hz default anti-buffer-bloat Wi-Fi
    int socket_fd_{-1};
    uint32_t frame_id_{0};
    std::chrono::steady_clock::time_point start_time_{std::chrono::steady_clock::now()};
    std::chrono::steady_clock::time_point last_send_time_{};
};

} // namespace telemetry::device::network
