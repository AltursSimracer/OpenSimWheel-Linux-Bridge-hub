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

#include "web/http_server.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <utility>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #pragma comment(lib, "ws2_32.lib")
#else
  #include <arpa/inet.h>
  #include <netinet/in.h>
  #include <sys/socket.h>
  #include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace telemetry::web {

namespace {

std::string_view flag_to_string(FiaFlag flag) noexcept {
    switch (flag) {
        case FiaFlag::Green:  return "green";
        case FiaFlag::Yellow: return "yellow";
        case FiaFlag::Blue:   return "blue";
        case FiaFlag::Red:    return "red";
        case FiaFlag::Black:  return "black";
        case FiaFlag::White:  return "white";
        default:              return "none";
    }
}

std::string gear_to_string(int8_t gear) {
    if (gear < 0) return "R";
    if (gear == 0) return "N";
    return std::to_string(gear);
}

std::string_view mime_type_for(std::string_view path) noexcept {
    if (path.ends_with(".html")) return "text/html; charset=utf-8";
    if (path.ends_with(".js"))   return "application/javascript; charset=utf-8";
    if (path.ends_with(".css"))  return "text/css; charset=utf-8";
    if (path.ends_with(".json")) return "application/json; charset=utf-8";
    if (path.ends_with(".png"))  return "image/png";
    if (path.ends_with(".svg"))  return "image/svg+xml";
    if (path.ends_with(".ico"))  return "image/x-icon";
    return "application/octet-stream";
}

double clean_num(double v) noexcept {
    return std::isfinite(v) ? v : 0.0;
}

} // namespace

HttpTelemetryServer::HttpTelemetryServer(uint16_t port, std::string web_root)
    : port_(port), web_root_(std::move(web_root)) {}

HttpTelemetryServer::~HttpTelemetryServer() {
    stop();
}

void HttpTelemetryServer::update_telemetry(const TelemetryFrame& frame, std::string_view sim_name) {
    std::lock_guard<std::mutex> lock(state_mtx_);
    latest_frame_ = frame;
    active_sim_ = std::string(sim_name);
    last_update_ = std::chrono::steady_clock::now();
}

std::string HttpTelemetryServer::resolve_safe_web_path(std::string_view web_root, std::string_view url_path) {
    // Rimuove eventuali parametri query (?...)
    const auto qpos = url_path.find('?');
    if (qpos != std::string_view::npos) {
        url_path = url_path.substr(0, qpos);
    }

    // Mappa le scorciatoie URL alle pagine HTML esatte
    std::string mapped;
    if (url_path == "/" || url_path.empty()) {
        mapped = "livedash.html";
    } else if (url_path == "/gt3") {
        mapped = "livedash_gt3.html";
    } else if (url_path == "/hybrid") {
        mapped = "livedash_hybrid.html";
    } else if (url_path == "/studio") {
        mapped = "dash_studio.html";
    } else if (url_path == "/laps") {
        mapped = "laps.html";
    } else if (url_path == "/timing") {
        mapped = "timing.html";
    } else {
        while (!url_path.empty() && url_path.front() == '/') {
            url_path.remove_prefix(1);
        }
        mapped = std::string(url_path);
    }

    // Blocca qualsiasi tentativo di risalita directory (..) o backslash
    if (mapped.find("..") != std::string::npos || mapped.find('\\') != std::string::npos) {
        return "";
    }

    const fs::path base = fs::weakly_canonical(fs::path(web_root));
    const fs::path candidate = fs::weakly_canonical(base / mapped);

    // Verifica che il percorso finale resti strettamente dentro web_root
    const std::string base_str = base.string();
    const std::string cand_str = candidate.string();
    if (cand_str.rfind(base_str, 0) != 0) {
        return "";
    }

    return cand_str;
}

std::string HttpTelemetryServer::build_telemetry_json() const {
    TelemetryFrame f{};
    std::string sim;
    bool connected = false;

    {
        std::lock_guard<std::mutex> lock(state_mtx_);
        f = latest_frame_;
        sim = active_sim_;
        if (last_update_.time_since_epoch().count() != 0) {
            const double age = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - last_update_).count();
            connected = (age < 1.5);
        }
    }

    uint8_t led_pct = f.led_pct;
    if (led_pct == 0 && f.max_rpm > 0.0f && f.rpm > 0.0f) {
        led_pct = static_cast<uint8_t>(std::clamp(std::round((f.rpm / f.max_rpm) * 100.0f), 0.0f, 100.0f));
    }

    std::ostringstream ss;
    ss << std::fixed << std::setprecision(2);
    ss << "{"
       << "\"connected\":" << (connected ? "true" : "false") << ","
       << "\"sim\":\"" << sim << "\","
       << "\"gear\":\"" << gear_to_string(f.gear) << "\","
       << "\"speed\":" << static_cast<int>(std::round(clean_num(f.speed_kmh))) << ","
       << "\"rpm\":" << static_cast<int>(std::round(clean_num(f.rpm))) << ","
       << "\"max_rpm\":" << static_cast<int>(std::round(clean_num(f.max_rpm))) << ","
       << "\"led_pct\":" << static_cast<int>(led_pct) << ","
       << "\"fuel\":" << clean_num(f.fuel_liters) << ","
       << "\"fuel_laps\":" << clean_num(f.fuel_laps_remaining) << ","
       << "\"brake_fl\":" << clean_num(f.brake_temp_c[0]) << ","
       << "\"brake_fr\":" << clean_num(f.brake_temp_c[1]) << ","
       << "\"brake_rl\":" << clean_num(f.brake_temp_c[2]) << ","
       << "\"brake_rr\":" << clean_num(f.brake_temp_c[3]) << ","
       << "\"throttle\":" << clean_num(f.throttle) << ","
       << "\"brake\":" << clean_num(f.brake) << ","
       << "\"clutch\":" << clean_num(f.clutch) << ","
       << "\"tc\":" << static_cast<int>(f.tc) << ","
       << "\"abs\":" << static_cast<int>(f.abs) << ","
       << "\"bias\":" << clean_num(f.brake_bias) << ","
       << "\"brake_bias\":" << clean_num(f.brake_bias) << ","
       << "\"flag\":\"" << flag_to_string(f.flag) << "\","
       << "\"ers\":" << clean_num(f.ers_pct) << ","
       << "\"battery_pct\":" << clean_num(f.ers_pct) << ","
       << "\"ers_active\":" << (f.ers_active ? 1 : 0) << ","
       << "\"drs\":" << (f.drs_active ? 1 : 0) << ","
       << "\"drs_avail\":" << (f.drs_available ? 1 : 0) << ","
       << "\"tyre_fl\":" << clean_num(f.tyre_temp_c[0]) << ","
       << "\"tyre_fr\":" << clean_num(f.tyre_temp_c[1]) << ","
       << "\"tyre_rl\":" << clean_num(f.tyre_temp_c[2]) << ","
       << "\"tyre_rr\":" << clean_num(f.tyre_temp_c[3]) << ","
       << "\"tyre_press\":[" << clean_num(f.tyre_press_psi[0]) << "," << clean_num(f.tyre_press_psi[1]) << ","
                            << clean_num(f.tyre_press_psi[2]) << "," << clean_num(f.tyre_press_psi[3]) << "],"
       << "\"tyre_wear\":[" << clean_num(f.tyre_wear_pct[0]) << "," << clean_num(f.tyre_wear_pct[1]) << ","
                           << clean_num(f.tyre_wear_pct[2]) << "," << clean_num(f.tyre_wear_pct[3]) << "]"
       << "}";
    return ss.str();
}

bool HttpTelemetryServer::start() {
    if (running_.load()) {
        return true;
    }

#ifdef _WIN32
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        return false;
    }
#endif

    const int fd = static_cast<int>(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    if (fd < 0) {
        return false;
    }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port_);

    if (bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) < 0 || listen(fd, 16) < 0) {
#ifdef _WIN32
        closesocket(fd);
#else
        ::close(fd);
#endif
        return false;
    }

    server_fd_ = fd;
    running_.store(true);
    worker_ = std::thread(&HttpTelemetryServer::accept_loop, this);
    return true;
}

void HttpTelemetryServer::stop() noexcept {
    if (!running_.exchange(false)) {
        return;
    }

    if (server_fd_ != -1) {
#ifdef _WIN32
        shutdown(server_fd_, SD_BOTH);
        closesocket(server_fd_);
#else
        shutdown(server_fd_, SHUT_RDWR);
        ::close(server_fd_);
#endif
        server_fd_ = -1;
    }

    if (worker_.joinable()) {
        worker_.join();
    }

#ifdef _WIN32
    WSACleanup();
#endif
}

void HttpTelemetryServer::accept_loop() {
    while (running_.load()) {
        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        const int client_fd = static_cast<int>(
            accept(server_fd_, reinterpret_cast<sockaddr*>(&client_addr), &client_len));
        if (client_fd < 0) {
            continue;
        }
        handle_client(client_fd);
#ifdef _WIN32
        closesocket(client_fd);
#else
        ::close(client_fd);
#endif
    }
}

void HttpTelemetryServer::handle_client(int client_fd) {
    std::string req_str;
    req_str.reserve(8192);
    std::array<char, 4096> chunk{};
    const auto n = recv(client_fd, chunk.data(), static_cast<int>(chunk.size()), 0);
    if (n <= 0) {
        return;
    }
    req_str.append(chunk.data(), static_cast<std::size_t>(n));

    const auto hdr_end = req_str.find("\r\n\r\n");
    if (hdr_end != std::string::npos) {
        const auto cl_pos = req_str.find("Content-Length:");
        if (cl_pos != std::string::npos && cl_pos < hdr_end) {
            const std::size_t content_len = static_cast<std::size_t>(std::strtoull(req_str.c_str() + cl_pos + 15, nullptr, 10));
            const std::size_t total_expected = hdr_end + 4 + std::min<std::size_t>(content_len, 2 * 1024 * 1024);
            while (req_str.size() < total_expected) {
                const auto r = recv(client_fd, chunk.data(), static_cast<int>(chunk.size()), 0);
                if (r <= 0) break;
                req_str.append(chunk.data(), static_cast<std::size_t>(r));
            }
        }
    }
    const std::string_view req(req_str);
    const auto line_end = req.find("\r\n");
    if (line_end == std::string_view::npos) {
        return;
    }

    const std::string_view first_line = req.substr(0, line_end);
    const auto sp1 = first_line.find(' ');
    if (sp1 == std::string_view::npos) return;
    const auto sp2 = first_line.find(' ', sp1 + 1);
    if (sp2 == std::string_view::npos) return;

    const std::string_view path = first_line.substr(sp1 + 1, sp2 - sp1 - 1);

    auto send_response = [&](int status, std::string_view status_text, std::string_view content_type, const std::string& body) {
        std::ostringstream hdr;
        hdr << "HTTP/1.1 " << status << " " << status_text << "\r\n"
            << "Content-Type: " << content_type << "\r\n"
            << "Content-Length: " << body.size() << "\r\n"
            << "Access-Control-Allow-Origin: *\r\n"
            << "Cache-Control: no-store\r\n"
            << "Connection: close\r\n\r\n";
        const std::string head_str = hdr.str();
        send(client_fd, head_str.data(), static_cast<int>(head_str.size()), 0);
        if (!body.empty()) {
            send(client_fd, body.data(), static_cast<int>(body.size()), 0);
        }
    };

    if (path == "/api/telemetry") {
        send_response(200, "OK", "application/json; charset=utf-8", build_telemetry_json());
        return;
    }

    auto sanitize_dash_name = [](std::string_view raw) -> std::string {
        std::string out;
        for (char c : raw) {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.') {
                out.push_back(c);
            }
        }
        if (out.empty()) out = "custom_dash.html";
        if (out.find("..") != std::string::npos) out = "custom_dash.html";
        if (out.size() < 5 || out.substr(out.size() - 5) != ".html") out += ".html";
        return out;
    };

    if (path == "/api/list_dashes") {
        std::ostringstream js;
        js << "[";
        bool first = true;
        std::error_code ec;
        if (std::filesystem::exists(web_root_, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(web_root_, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                const std::string fn = entry.path().filename().string();
                if (fn.rfind("custom_", 0) == 0 || fn.rfind("studio_", 0) == 0) {
                    if (fn.size() > 5 && fn.substr(fn.size() - 5) == ".html") {
                        if (!first) js << ",";
                        js << "\"" << fn << "\"";
                        first = false;
                    }
                }
            }
        }
        js << "]";
        send_response(200, "OK", "application/json; charset=utf-8", js.str());
        return;
    }

    if (path.rfind("/api/save_dash", 0) == 0 || path == "/api/save_custom_dash") {
        std::string raw_name = "custom_dash.html";
        const auto qpos = path.find("name=");
        if (qpos != std::string_view::npos) {
            raw_name = std::string(path.substr(qpos + 5));
        }
        std::string safe_name = sanitize_dash_name(raw_name);
        if (safe_name.rfind("custom_", 0) != 0 && safe_name.rfind("studio_", 0) != 0) {
            safe_name = "custom_" + safe_name;
        }
        const std::string body = (hdr_end != std::string::npos) ? req_str.substr(hdr_end + 4) : std::string{};
        if (!body.empty()) {
            std::filesystem::path target = std::filesystem::path(web_root_) / safe_name;
            std::ofstream out(target, std::ios::binary | std::ios::trunc);
            out.write(body.data(), static_cast<std::streamsize>(body.size()));
        }
        send_response(200, "OK", "application/json; charset=utf-8", "{\"ok\":true,\"file\":\"" + safe_name + "\"}");
        return;
    }

    if (path.rfind("/api/delete_dash", 0) == 0) {
        const auto qpos = path.find("name=");
        if (qpos != std::string_view::npos) {
            const std::string safe_name = sanitize_dash_name(path.substr(qpos + 5));
            if (safe_name.rfind("custom_", 0) == 0 || safe_name.rfind("studio_", 0) == 0) {
                std::error_code ec;
                std::filesystem::remove(std::filesystem::path(web_root_) / safe_name, ec);
            }
        }
        send_response(200, "OK", "application/json; charset=utf-8", "{\"ok\":true}");
        return;
    }

    const std::string file_path = resolve_safe_web_path(web_root_, path);
    if (file_path.empty()) {
        send_response(403, "Forbidden", "text/plain; charset=utf-8", "403 Forbidden");
        return;
    }

    std::ifstream file(file_path, std::ios::binary);
    if (!file.is_open()) {
        send_response(404, "Not Found", "text/plain; charset=utf-8", "404 Not Found");
        return;
    }

    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    send_response(200, "OK", mime_type_for(file_path), content);
}

} // namespace telemetry::web
