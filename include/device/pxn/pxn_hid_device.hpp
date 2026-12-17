#pragma once
#include "device/device_output.hpp"
#include "device/pxn/pxn_gt_one_protocol.hpp"
#include <chrono>
#include <cstdint>

#ifdef _WIN32
  #include <windows.h>
#endif

namespace telemetry::device::pxn {

class PxnHidDevice : public IDeviceOutput {
public:
    explicit PxnHidDevice(uint8_t shift_threshold_pct = 94) noexcept;
    ~PxnHidDevice() override;

    PxnHidDevice(const PxnHidDevice&) = delete;
    PxnHidDevice& operator=(const PxnHidDevice&) = delete;

    [[nodiscard]] std::string_view device_name() const noexcept override;
    [[nodiscard]] bool open() override;
    void close() noexcept override;
    [[nodiscard]] bool send(const TelemetryFrame& frame) override;

    [[nodiscard]] bool is_connected() const noexcept;
    void set_shift_threshold(uint8_t pct) noexcept;
    void set_led_range(uint8_t start_pct, uint8_t shift_pct) noexcept;

private:
#ifdef _WIN32
    using HandleType = HANDLE;
    static inline const HandleType INVALID_DEV = INVALID_HANDLE_VALUE;
#else
    using HandleType = int;
    static constexpr HandleType INVALID_DEV = -1;
#endif

    HandleType main_handle_{INVALID_DEV};
    HandleType ctrl_handle_{INVALID_DEV};

    uint8_t shift_threshold_pct_{94};
    uint8_t start_threshold_pct_{40};
    uint32_t frame_counter_{0};
    uint32_t btn_refresh_counter_{0};
    RgbColor last_btn_color_{0, 0, 0};

    std::chrono::steady_clock::time_point start_time_{std::chrono::steady_clock::now()};
    std::chrono::steady_clock::time_point last_open_try_{};
    std::chrono::steady_clock::time_point last_send_time_{};
    std::chrono::steady_clock::time_point last_keepalive_time_{};
};

} // namespace telemetry::device::pxn
