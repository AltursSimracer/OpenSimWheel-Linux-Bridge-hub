#pragma once
#include "core/telemetry_frame.hpp"
#include <cstdint>
#include <string_view>

namespace telemetry::device {

// Pacchetto di comando destinato all'hardware OpenSimWheel (LED, display, telemetria FFB)
struct OswCommand {
    uint16_t rpm_leds_mask{0};   // Bitmask per i LED contagiri sul volante
    uint8_t gear_display{0};     // Marcia da mostrare sul display
    float speed_kmh{0.0f};
    bool is_connected{false};
};

class IDeviceOutput {
public:
    virtual ~IDeviceOutput() = default;

    [[nodiscard]] virtual std::string_view device_name() const noexcept = 0;
    [[nodiscard]] virtual bool open() = 0;
    virtual void close() noexcept = 0;

    // Invia i dati elaborati al dispositivo HID/Seriale
    [[nodiscard]] virtual bool send(const OswCommand& cmd) = 0;
};

} // namespace telemetry::device
