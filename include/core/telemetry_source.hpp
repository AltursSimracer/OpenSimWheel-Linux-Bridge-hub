#pragma once
#include "core/telemetry_frame.hpp"
#include <optional>
#include <string_view>

namespace telemetry::core {

class ITelemetrySource {
public:
    virtual ~ITelemetrySource() = default;

    // Nome identificativo della sorgente (es. "ACC_Proton_SHM", "F1_UDP")
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;

    // Inizializza la connessione (apre file mappato /dev/shm o socket UDP)
    [[nodiscard]] virtual bool connect() = 0;

    // Chiude in modo pulito le risorse
    virtual void disconnect() noexcept = 0;

    // Legge l'ultimo frame disponibile senza bloccare (non-blocking)
    [[nodiscard]] virtual std::optional<TelemetryFrame> poll() = 0;
};

} // namespace telemetry::core
