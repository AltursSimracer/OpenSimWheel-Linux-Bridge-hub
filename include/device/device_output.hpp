#pragma once
#include "core/telemetry_frame.hpp"
#include <string_view>

namespace telemetry::device {

class IDeviceOutput {
public:
    virtual ~IDeviceOutput() = default;

    [[nodiscard]] virtual std::string_view device_name() const noexcept = 0;
    [[nodiscard]] virtual bool open() = 0;
    virtual void close() noexcept = 0;

    [[nodiscard]] virtual bool send(const TelemetryFrame& frame) = 0;
};

} // namespace telemetry::device
