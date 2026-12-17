#pragma once
#include "core/telemetry_source.hpp"
#include "device/device_output.hpp"

namespace telemetry::core {

class BridgeEngine {
public:
    BridgeEngine(ITelemetrySource& source, device::IDeviceOutput& output) noexcept;

    // Esegue un singolo ciclo di aggiornamento (lettura -> elaborazione -> invio)
    // Restituisce true se un frame valido è stato inoltrato all'hardware
    bool tick();

    // Calcola la bitmask a 16 LED in base ai giri attuali e al limitatore
    [[nodiscard]] static uint16_t compute_rpm_leds(float rpm, float max_rpm) noexcept;

private:
    ITelemetrySource& source_;
    device::IDeviceOutput& output_;
    float max_rpm_{8500.0f};
};

} // namespace telemetry::core
