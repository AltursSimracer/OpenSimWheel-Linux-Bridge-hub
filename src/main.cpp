/*
 * OpenSimWheel HUB 2 - Telemetry & Direct Drive Control Suite
 * Copyright (C) 2026 AltursSimracer
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://gnu.org>.
 */

#include "adapters/multi_port_udp_source.hpp"
#include "core/bridge_engine.hpp"
#include "core/composite_output.hpp"
#include "core/ini_config.hpp"
#include "device/network/f1_udp_output.hpp"
#include "device/pxn/pxn_hid_device.hpp"
#include "device/wheels/multi_wheel_hid_device.hpp"
#include "web/http_server.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {
std::atomic<bool> g_running{true};

void handle_signal(int) {
    g_running.store(false);
}
} // namespace

int main(int argc, char* argv[]) {
    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    const std::string config_path = "config.ini";
    telemetry::core::IniConfig ini;
    if (!ini.load(config_path)) {
        ini.apply_hub_settings(telemetry::core::HubSettings{});
        (void)ini.save(config_path);
        std::cout << "[CONFIG] Creato nuovo file config.ini con impostazioni predefinite.\n";
    }
    auto settings = ini.to_hub_settings();

    bool demo_mode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--demo") == 0) {
            demo_mode = true;
        } else if (std::strcmp(argv[i], "--ip") == 0 && i + 1 < argc) {
            settings.target_ip = argv[++i];
        } else if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            settings.target_udp_port = static_cast<uint16_t>(std::stoi(argv[++i]));
        }
    }

    std::cout << "=== OpenSimWheel Linux Bridge Hub v1.9.0 (C++20) ===\n";

    telemetry::web::HttpTelemetryServer http_server(settings.http_port, "web");
    if (settings.enable_http_server && http_server.start()) {
        std::cout << "[OK] Dashboard Web attiva su http://localhost:" << settings.http_port << "\n";
    }

    telemetry::device::pxn::PxnHidDevice pxn_wheel(settings.shift_led_pct);
    telemetry::device::wheels::MultiWheelHidDevice multi_wheel;
    telemetry::device::network::F1UdpOutput f1_udp_out(settings.target_ip, settings.target_udp_port, 40);

    telemetry::core::CompositeOutput router;
    if (settings.enable_pxn_hid) {
        router.add_output(pxn_wheel);
        if (pxn_wheel.open()) {
            std::cout << "[OK] Volante PXN VD10 / GT ONE connesso e sbloccato!\n";
        }
    }
    if (settings.enable_multi_wheel_hid) {
        router.add_output(multi_wheel);
        if (!pxn_wheel.is_connected() && multi_wheel.open()) {
            std::cout << "[OK] Volante rilevato: " << multi_wheel.device_name() << "\n";
        }
    }
    if (settings.enable_f1_udp) {
        router.add_output(f1_udp_out);
        if (f1_udp_out.open()) {
            std::cout << "[OK] Uscita F1 UDP (40Hz) attiva verso "
                      << settings.target_ip << ":" << settings.target_udp_port << "\n";
        }
    }

    if (demo_mode) {
        std::cout << "[DEMO] Simulazione giri motore attiva (premi Ctrl+C per uscire)...\n";
        const auto start = std::chrono::steady_clock::now();
        while (g_running.load()) {
            const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            const double wave = (std::sin(t * 1.8) + 1.0) * 0.5;

            telemetry::TelemetryFrame demo{};
            demo.max_rpm = 8500.0f;
            demo.rpm = static_cast<float>(2200.0 + wave * 6300.0);
            demo.speed_kmh = static_cast<float>(60.0 + wave * 220.0);
            demo.gear = static_cast<int8_t>(1 + static_cast<int>(wave * 5.0));
            demo.drs_active = (wave > 0.85);

            http_server.update_telemetry(demo, "Demo_Mode");
            (void)router.send(demo);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    } else {
        std::vector<uint16_t> ports{9001, 9003, 9005, 9007, 9009, 7576};
        if (settings.listen_udp_port != 0) {
            ports.push_back(settings.listen_udp_port);
        }

        telemetry::adapters::MultiPortUdpSource sniffer(ports);
        if (!sniffer.connect()) {
            std::cerr << "[ERRORE] Impossibile aprire le porte UDP dei simulatori.\n";
            return 1;
        }
        std::cout << "[OK] In ascolto sui simulatori (porte 9001, 9003, 9005, 9007, 9009, 7576)...\n";
        std::cout << "Premi Ctrl+C per arrestare in sicurezza.\n";

        uint16_t last_port = 0;

        while (g_running.load()) {
            const auto frame = sniffer.poll();
            if (frame.has_value()) {
                const uint16_t cur_port = sniffer.active_port();
                if (cur_port != 0 && cur_port != last_port) {
                    last_port = cur_port;
                    std::cout << "[TELEMETRIA] Segnale agganciato dalla porta UDP " << cur_port << "\n";
                }
                http_server.update_telemetry(*frame, "UDP_" + std::to_string(cur_port));
                (void)router.send(*frame);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        sniffer.disconnect();
    }

    std::cout << "\nChiusura pulita del bridge...\n";
    http_server.stop();
    router.close();
    return 0;
}
