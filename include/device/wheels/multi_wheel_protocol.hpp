#pragma once
#include "core/telemetry_frame.hpp"
#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace telemetry::device::wheels {

enum class WheelBrand : uint8_t {
    None = 0,
    Logitech = 1,
    Fanatec = 2,
    Moza = 3,
    Simagic = 4
};

struct HidReportBuffer {
    std::array<uint8_t, 16> data{};
    std::size_t length{0};

    [[nodiscard]] std::span<const uint8_t> view() const noexcept {
        return {data.data(), length};
    }
};

class MultiWheelProtocol {
public:
    // Riconosce la marca dal testo maiuscolo del file /sys/class/hidraw/hidrawX/device/uevent
    [[nodiscard]] static WheelBrand detect_from_uevent(std::string_view uppercase_uevent) noexcept;
    [[nodiscard]] static std::string_view brand_name(WheelBrand brand) noexcept;

    // Genera il pacchetto HID esatto per la marca rilevata
    [[nodiscard]] static HidReportBuffer encode_telemetry(
        WheelBrand brand,
        const TelemetryFrame& frame) noexcept;
};

} // namespace telemetry::device::wheels
