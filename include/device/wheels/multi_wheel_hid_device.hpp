#pragma once
#include "device/device_output.hpp"
#include "device/wheels/multi_wheel_protocol.hpp"
#include <chrono>

#ifdef _WIN32
  #include <windows.h>
#endif

namespace telemetry::device::wheels {

class MultiWheelHidDevice : public IDeviceOutput {
public:
    MultiWheelHidDevice() noexcept = default;
    ~MultiWheelHidDevice() override;

    MultiWheelHidDevice(const MultiWheelHidDevice&) = delete;
    MultiWheelHidDevice& operator=(const MultiWheelHidDevice&) = delete;

    [[nodiscard]] std::string_view device_name() const noexcept override;
    [[nodiscard]] bool open() override;
    void close() noexcept override;
    [[nodiscard]] bool send(const TelemetryFrame& frame) override;

    [[nodiscard]] bool is_connected() const noexcept;
    [[nodiscard]] WheelBrand detected_brand() const noexcept;

private:
#ifdef _WIN32
    using HandleType = HANDLE;
    static inline const HandleType INVALID_DEV = INVALID_HANDLE_VALUE;
#else
    using HandleType = int;
    static constexpr HandleType INVALID_DEV = -1;
#endif

    HandleType handle_{INVALID_DEV};
    WheelBrand brand_{WheelBrand::None};
    std::chrono::steady_clock::time_point last_open_try_{};
    std::chrono::steady_clock::time_point last_send_time_{};
};

} // namespace telemetry::device::wheels
