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

#pragma once
#include "core/telemetry_frame.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace telemetry::web {

class HttpTelemetryServer {
public:
    HttpTelemetryServer(uint16_t port = 8080, std::string web_root = "web");
    ~HttpTelemetryServer();

    HttpTelemetryServer(const HttpTelemetryServer&) = delete;
    HttpTelemetryServer& operator=(const HttpTelemetryServer&) = delete;

    [[nodiscard]] bool start();
    void stop() noexcept;
    [[nodiscard]] bool is_running() const noexcept { return running_.load(); }

    // Aggiorna in modo thread-safe l'ultimo frame telemetrico ricevuto dal bridge
    void update_telemetry(const TelemetryFrame& frame, std::string_view sim_name = "LiveSim");

    // Genera il JSON compatibile al 100% con livedash.html e dash_studio.html
    [[nodiscard]] std::string build_telemetry_json() const;

    // Verifica di sicurezza: risolve il percorso relativo dentro web_root impedendo Path Traversal (..)
    [[nodiscard]] static std::string resolve_safe_web_path(std::string_view web_root, std::string_view url_path);

private:
    void accept_loop();
    void handle_client(int client_fd);

    uint16_t port_{8080};
    std::string web_root_{"web"};
    int server_fd_{-1};
    std::atomic<bool> running_{false};
    std::thread worker_;

    mutable std::mutex state_mtx_;
    TelemetryFrame latest_frame_{};
    std::string active_sim_{"In attesa..."};
    std::chrono::steady_clock::time_point last_update_{};
};

} // namespace telemetry::web
