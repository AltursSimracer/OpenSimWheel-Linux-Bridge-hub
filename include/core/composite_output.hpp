#pragma once
#include "device/device_output.hpp"
#include <vector>

namespace telemetry::core {

// Router di uscita multiplo: inoltra ogni frame a tutti i dispositivi registrati
// (es. PXN HID + Multi-Wheel HID + F1 UDP Wi-Fi) senza fermarsi se uno è scollegato
class CompositeOutput : public device::IDeviceOutput {
public:
    void add_output(device::IDeviceOutput& output);

    [[nodiscard]] std::string_view device_name() const noexcept override;
    [[nodiscard]] bool open() override;
    void close() noexcept override;
    [[nodiscard]] bool send(const TelemetryFrame& frame) override;

private:
    std::vector<device::IDeviceOutput*> outputs_;
};

} // namespace telemetry::core
