#include "adapters/multi_port_udp_source.hpp"
#include "core/bridge_engine.hpp"
#include "core/composite_output.hpp"
#include "device/network/f1_udp_output.hpp"
#include "device/pxn/pxn_hid_device.hpp"
#include "device/wheels/multi_wheel_hid_device.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>

namespace {
std::atomic<bool> g_running{true};

void handle_signal(int) {
    g_running.store(false);
}
} // namespace

int main(int argc, char* argv[]) {
    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    bool demo_mode = false;
    std::string target_ip = "127.0.0.1";
    uint16_t target_port = 20777;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--demo") == 0) {
            demo_mode = true;
        } else if (std::strcmp(argv[i], "--ip") == 0 && i + 1 < argc) {
            target_ip = argv[++i];
        } else if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            target_port = static_cast<uint16_t>(std::stoi(argv[++i]));
        }
    }

    std::cout << "=== OpenSimWheel Linux Bridge Hub v0.1.0 (C++20) ===\n";

    // 1. Configura i dispositivi di uscita
    telemetry::device::pxn::PxnHidDevice pxn_wheel(94);
    telemetry::device::wheels::MultiWheelHidDevice multi_wheel;
    telemetry::device::network::F1UdpOutput f1_udp_out(target_ip, target_port, 40);

    telemetry::core::CompositeOutput router;
    router.add_output(pxn_wheel);
    router.add_output(multi_wheel);
    router.add_output(f1_udp_out);

    if (pxn_wheel.open()) {
        std::cout << "[OK] Volante PXN VD10 / GT ONE connesso e sbloccato!\n";
    } else if (multi_wheel.open()) {
        std::cout << "[OK] Volante rilevato: " << multi_wheel.device_name() << "\n";
    } else {
        std::cout << "[INFO] Nessun volante USB rilevato al momento (ricerca automatica attiva)\n";
    }

    if (f1_udp_out.open()) {
        std::cout << "[OK] Uscita F1 UDP (40Hz) attiva verso " << target_ip << ":" << target_port << "\n";
    }

    if (demo_mode) {
        std::cout << "[DEMO] Simulazione giri motore attiva (premi Ctrl+C per uscire)...\n";
        const auto start = std::chrono::steady_clock::now();
        while (g_running.load()) {
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            const double wave = (std::sin(t * 1.8) + 1.0) * 0.5; // 0.0 -> 1.0

            telemetry::TelemetryFrame demo{};
            demo.max_rpm = 8500.0f;
            demo.rpm = static_cast<float>(2200.0 + wave * 6300.0);
            demo.speed_kmh = static_cast<float>(60.0 + wave * 220.0);
            demo.gear = static_cast<int8_t>(1 + static_cast<int>(wave * 5.0));
            demo.drs_active = (wave > 0.85);

            router.send(demo);
            std::this_thread::sleep_for(std::chrono::milliseconds(10)); // 100Hz
        }
    } else {
        telemetry::adapters::MultiPortUdpSource sniffer({9001, 9003, 9005, 9007, 9009, 7576});
        if (!sniffer.connect()) {
            std::cerr << "[ERRORE] Impossibile aprire le porte UDP dei simulatori.\n";
            return 1;
        }
        std::cout << "[OK] In ascolto sui simulatori (porte 9001, 9003, 9005, 9007, 9009, 7576)...\n";
        std::cout << "Premi Ctrl+C per arrestare in sicurezza.\n";

        telemetry::core::BridgeEngine bridge(sniffer, router);
        uint16_t last_port = 0;

        while (g_running.load()) {
            if (bridge.tick()) {
                const uint16_t cur_port = sniffer.active_port();
                if (cur_port != 0 && cur_port != last_port) {
                    last_port = cur_port;
                    std::cout << "[TELEMETRIA] Segnale agganciato dalla porta UDP " << cur_port << "\n";
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10)); // 100Hz
        }
        sniffer.disconnect();
    }

    std::cout << "\nChiusura pulita del bridge...\n";
    router.close();
    return 0;
}
