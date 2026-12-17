#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace telemetry::ui {

// Generatore nativo di matrici QR Code (Versione 2-4, ECC Low) senza dipendenze esterne
class QrMatrix {
public:
    [[nodiscard]] static QrMatrix encode(std::string_view text);

    [[nodiscard]] int size() const noexcept { return size_; }
    [[nodiscard]] bool module_at(int x, int y) const noexcept;

private:
    int size_{0};
    std::vector<uint8_t> modules_;
};

// Rileva l'indirizzo IP locale della scheda di rete (es. 192.168.1.x) per il QR Code
[[nodiscard]] std::string detect_local_lan_ip();

} // namespace telemetry::ui
