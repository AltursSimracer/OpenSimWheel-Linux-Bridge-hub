#include "osw/user_paths.hpp"
#include "osw/web_server.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>

namespace osw {
namespace {

void close_sock(SocketHandle s) noexcept {
    if (s != INVALID_SOCK) {
#ifdef _WIN32
        ::closesocket(s);
#else
        ::close(s);
#endif
    }
}

[[nodiscard]] std::string escape_json(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c; break;
        }
    }
    return out;
}

[[nodiscard]] std::string_view content_type_for(const std::filesystem::path& p) noexcept {
    const auto ext = p.extension().string();
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".js") return "application/javascript; charset=utf-8";
    if (ext == ".json") return "application/json; charset=utf-8";
    if (ext == ".png") return "image/png";
    if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".ico") return "image/x-icon";
    return "application/octet-stream";
}

[[nodiscard]] std::string make_http_response(int code, std::string_view status, std::string_view ctype, std::string_view body) {
    std::ostringstream hdr;
    hdr << "HTTP/1.1 " << code << " " << status << "\r\n"
        << "Content-Type: " << ctype << "\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Access-Control-Allow-Origin: *\r\n"
        << "Cache-Control: no-store, no-cache, must-revalidate\r\n"
        << "Connection: close\r\n\r\n";
    std::string res = hdr.str();
    res.append(body);
    return res;
}

} // namespace

LiveDashServer::LiveDashServer(DashState& shared_state, std::mutex& state_mutex, std::filesystem::path web_dir)
    : state_(shared_state), mtx_(state_mutex), web_dir_(std::move(web_dir)) {}

LiveDashServer::~LiveDashServer() { stop(); }

bool LiveDashServer::start(uint16_t port) {
    if (running_.load(std::memory_order_acquire)) return true;
#ifdef _WIN32
    UdpSocket ensure_wsa;
    server_fd_ = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
#else
    server_fd_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP);
#endif
    if (server_fd_ == INVALID_SOCK) return false;
    int opt = 1;
    ::setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);
    if (::bind(server_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 || ::listen(server_fd_, 16) < 0) {
        close_sock(server_fd_);
        server_fd_ = INVALID_SOCK;
        return false;
    }
    running_.store(true, std::memory_order_release);
    accept_thread_ = std::jthread([this](std::stop_token st) { accept_loop(st); });
    return true;
}

void LiveDashServer::stop() {
    running_.store(false, std::memory_order_release);
    if (accept_thread_.joinable()) accept_thread_.request_stop();
    const SocketHandle fd = server_fd_.exchange(INVALID_SOCK, std::memory_order_acq_rel);
    if (fd != INVALID_SOCK) {
#ifdef _WIN32
        ::shutdown(fd, SD_BOTH);
#else
        ::shutdown(fd, SHUT_RDWR);
#endif
        close_sock(fd);
    }
    if (accept_thread_.joinable()) accept_thread_.join();
    while (active_workers_.load(std::memory_order_acquire) > 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

void LiveDashServer::accept_loop(std::stop_token stoken) {
    while (!stoken.stop_requested() && running_.load(std::memory_order_acquire)) {
        const SocketHandle sfd = server_fd_.load(std::memory_order_acquire);
        if (sfd == INVALID_SOCK) break;
        sockaddr_in client_addr{};
        socklen_t len = sizeof(client_addr);
        SocketHandle cfd = ::accept(sfd, reinterpret_cast<sockaddr*>(&client_addr), &len);
        if (cfd == INVALID_SOCK) continue;
        if (stoken.stop_requested() || !running_.load(std::memory_order_acquire)) {
            close_sock(cfd);
            break;
        }
        active_workers_.fetch_add(1, std::memory_order_acq_rel);
        std::thread([this, cfd]() {
            handle_client(cfd);
            active_workers_.fetch_sub(1, std::memory_order_acq_rel);
        }).detach();
    }
}

std::string LiveDashServer::build_telemetry_json() {
    std::lock_guard<std::mutex> lk(mtx_);
    lap_analyzer_.update(state_);
    session_timing_.update(state_);
    const double now = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    const bool connected = (now - state_.last_ts) < 1.5;
    const double hz = connected ? state_.hz : 0.0;

    if (state_.last_lap > 1.0 &&
        (lap_history_.empty() || std::abs(lap_history_.front().time - state_.last_lap) > 0.002 ||
         lap_history_.front().lap != state_.lap - 1)) {
        LapHistoryEntry entry;
        entry.lap = std::max(1, state_.lap - 1);
        entry.time = std::round(state_.last_lap * 1000.0) / 1000.0;
        entry.s1 = state_.s1;
        entry.s2 = state_.s2;
        entry.s3 = state_.s3;
        lap_history_.insert(lap_history_.begin(), entry);
        if (lap_history_.size() > 25) lap_history_.resize(25);
    }

    auto fix_imo = [](double t_val, const std::array<double, 3>& imo) -> std::array<double, 3> {
        if (t_val > 0.0 && imo[0] == 0.0 && imo[1] == 0.0 && imo[2] == 0.0) return {t_val, t_val, t_val};
        return imo;
    };
    const auto imo_fl = fix_imo(state_.tyre_fl, state_.tyre_fl_imo);
    const auto imo_fr = fix_imo(state_.tyre_fr, state_.tyre_fr_imo);
    const auto imo_rl = fix_imo(state_.tyre_rl, state_.tyre_rl_imo);
    const auto imo_rr = fix_imo(state_.tyre_rr, state_.tyre_rr_imo);

    const auto sess = std::make_pair(state_.track, state_.car);
    if (sess != last_session_) {
        delta_tracker_.reset_session();
        last_session_ = sess;
    }
    const double dist = state_.lap_dist > 0.0 ? state_.lap_dist : (state_.lap_progress * 5000.0);
    delta_tracker_.update(
        state_.lap, dist, state_.cur_lap, state_.last_lap,
        state_.lap_valid, state_.in_pit,
        state_.delta_last, state_.delta_best, state_.delta_ext,
        state_.predicted_lap
    );
    state_.predicted_valid = state_.lap_valid;

    auto serialize_delta = [](const DeltaResult& d) -> std::string {
        std::ostringstream ds;
        ds << std::fixed << std::setprecision(3);
        ds << "{\"available\":" << (d.available ? "true" : "false");
        if (d.available && d.value.has_value()) {
            ds << ",\"value\":" << *d.value << ",\"ref_lap\":" << d.ref_lap
               << ",\"ref_total_time\":" << d.ref_total_time << ",\"reason\":null";
        } else {
            ds << ",\"value\":null,\"reason\":\"" << reason_to_str(d.reason) << "\"";
        }
        ds << "}";
        return ds.str();
    };

    std::ostringstream js;
    js << std::fixed << std::setprecision(3);
    js << "{"
       << "\"connected\":" << (connected ? "true" : "false") << ","
       << "\"sim\":\"" << escape_json(state_.sim) << "\","
       << "\"track\":\"" << escape_json(state_.track) << "\","
       << "\"car\":\"" << escape_json(state_.car) << "\","
       << "\"car_class\":\"" << escape_json(state_.car_class) << "\","
       << "\"default_dash\":\"" << escape_json(default_dash_) << "\","
       << "\"hz\":" << hz << ",\"packets\":" << state_.packets << ","
       << "\"rpm\":" << state_.rpm << ",\"max_rpm\":" << state_.max_rpm << ","
       << "\"speed\":" << state_.speed << ",\"top_speed\":" << state_.top_speed << ","
       << "\"gear\":\"" << escape_json(state_.gear) << "\",\"led_pct\":" << state_.led_pct << ","
       << "\"throttle\":" << state_.throttle << ",\"brake\":" << state_.brake << ",\"clutch\":" << state_.clutch << ","
       << "\"fuel\":" << state_.fuel << ",\"fuel_cap\":" << state_.fuel_cap << ","
       << "\"fuel_laps\":" << state_.fuel_laps << ",\"fuel_per_lap\":" << state_.fuel_per_lap << ","
       << "\"delta_t\":" << state_.delta_t << ",\"predicted_lap\":" << state_.predicted_lap << ","
       << "\"predicted_valid\":" << (state_.predicted_valid ? "true" : "false") << ","
       << "\"deltas\":{\"last\":" << serialize_delta(state_.delta_last)
       << ",\"best\":" << serialize_delta(state_.delta_best)
       << ",\"ext\":" << serialize_delta(state_.delta_ext) << "},"
       << "\"tc\":" << state_.tc << ",\"abs\":" << state_.abs << ","
       << "\"bias\":" << state_.bias << ",\"brake_bias\":" << state_.brake_bias << ","
       << "\"flag\":\"" << escape_json(state_.flag) << "\","
       << "\"pit_limiter\":" << (state_.in_pit ? "true" : "false") << ",\"in_pit\":" << (state_.in_pit ? "true" : "false") << ","
       << "\"battery_pct\":" << state_.ers << ",\"ers\":" << state_.ers << ","
       << "\"ers_active\":" << state_.ers_active << ",\"ers_charging\":" << state_.ers_charging << ",\"ers_mode\":" << state_.ers_mode << ","
       << "\"drs\":" << state_.drs << ",\"drs_avail\":" << state_.drs_avail << ","
       << "\"engine_temp\":" << state_.engine_temp << ",\"water_temp\":" << state_.engine_temp << ",\"oil_temp\":" << state_.engine_temp << ",";

    js << "\"air_temp\":22.0,\"track_temp\":28.0,"
       << "\"brake_fl\":" << state_.brake_fl << ",\"brake_fr\":" << state_.brake_fr << ","
       << "\"brake_rl\":" << state_.brake_rl << ",\"brake_rr\":" << state_.brake_rr << ",\"brake_warn\":" << state_.brake_warn << ","
       << "\"spotter_left\":" << state_.spotter_left << ",\"spotter_right\":" << state_.spotter_right << ","
       << "\"gap_ahead\":" << state_.gap_ahead << ",\"gap_behind\":" << state_.gap_behind << ","
       << "\"tyre_fl\":" << state_.tyre_fl << ",\"tyre_fr\":" << state_.tyre_fr << ","
       << "\"tyre_rl\":" << state_.tyre_rl << ",\"tyre_rr\":" << state_.tyre_rr << ","
       << "\"has_imo\":" << (state_.has_imo ? "true" : "false") << ","
       << "\"tyre_fl_imo\":[" << imo_fl[0] << "," << imo_fl[1] << "," << imo_fl[2] << "],"
       << "\"tyre_fr_imo\":[" << imo_fr[0] << "," << imo_fr[1] << "," << imo_fr[2] << "],"
       << "\"tyre_rl_imo\":[" << imo_rl[0] << "," << imo_rl[1] << "," << imo_rl[2] << "],"
       << "\"tyre_rr_imo\":[" << imo_rr[0] << "," << imo_rr[1] << "," << imo_rr[2] << "],"
       << "\"tyre_press\":[" << state_.tyre_press[0] << "," << state_.tyre_press[1] << "," << state_.tyre_press[2] << "," << state_.tyre_press[3] << "],"
       << "\"tyre_wear\":[" << state_.tyre_wear[0] << "," << state_.tyre_wear[1] << "," << state_.tyre_wear[2] << "," << state_.tyre_wear[3] << "],"
       << "\"cur_lap\":" << state_.cur_lap << ",\"best_lap\":" << state_.best_lap << ",\"last_lap\":" << state_.last_lap << ","
       << "\"lap_valid\":" << (state_.lap_valid ? "true" : "false") << ",\"lap_progress\":" << state_.lap_progress << ","
       << "\"s1\":" << state_.s1 << ",\"s2\":" << state_.s2 << ",\"s3\":" << state_.s3 << ","
       << "\"lap\":" << state_.lap << ",\"lap_current\":" << state_.lap << ",\"pos\":" << state_.pos << ","
       << "\"lap_history\":[";

    for (std::size_t i = 0; i < lap_history_.size(); ++i) {
        if (i > 0) js << ",";
        js << "{\"lap\":" << lap_history_[i].lap << ",\"time\":" << lap_history_[i].time
           << ",\"s1\":" << lap_history_[i].s1 << ",\"s2\":" << lap_history_[i].s2 << ",\"s3\":" << lap_history_[i].s3 << "}";
    }
    js << "],\"lap_times\":[";
    for (std::size_t i = 0; i < lap_history_.size(); ++i) {
        if (i > 0) js << ",";
        js << lap_history_[i].time;
    }
    js << "],\"standings\":[";
    for (std::size_t i = 0; i < state_.standings.size(); ++i) {
        if (i > 0) js << ",";
        const auto& st = state_.standings[i];
        js << "{\"pos\":" << st.pos << ",\"driver\":\"" << escape_json(st.driver) << "\","
           << "\"car\":\"" << escape_json(st.car) << "\",\"lap\":" << st.lap
           << ",\"best_lap\":" << st.best_lap << ",\"last_lap\":" << st.last_lap << "}";
    }
    js << "]}";
    return js.str();
}

void LiveDashServer::handle_client(SocketHandle client_fd) {
    std::array<char, 4096> req_buf{};
    const auto n = ::recv(client_fd, req_buf.data(), static_cast<int>(req_buf.size() - 1), 0);
    if (n <= 0) { close_sock(client_fd); return; }

    const std::string_view req{req_buf.data(), static_cast<std::size_t>(n)};
    const std::size_t line_end = req.find("\r\n");
    const std::string_view first_line = (line_end != std::string_view::npos) ? req.substr(0, line_end) : req;

    std::string_view path = "/";
    if (first_line.starts_with("GET ")) {
        const std::string_view rest = first_line.substr(4);
        const std::size_t sp = rest.find(' ');
        if (sp != std::string_view::npos) path = rest.substr(0, sp);
    }
    const std::size_t qpos = path.find('?');
    if (qpos != std::string_view::npos) path = path.substr(0, qpos);

    std::string full;
    if (first_line.starts_with("POST /api/dash/save")) {
        const std::size_t hdr_end = req.find("\r\n\r\n");
        std::string body = (hdr_end != std::string_view::npos) ? std::string(req.substr(hdr_end + 4)) : std::string{};
        if (body.size() > 2 && body.size() < 65536) {
            std::ofstream out(osw::paths::user_data_dir() / "custom_dash.json", std::ios::binary);
            if (out.is_open()) {
                out << body;
                full = make_http_response(200, "OK", "application/json; charset=utf-8", "{\"ok\":true}");
            } else {
                full = make_http_response(500, "Error", "application/json; charset=utf-8", "{\"ok\":false}");
            }
        } else {
            full = make_http_response(400, "Bad Request", "application/json; charset=utf-8", "{\"ok\":false}");
        }
    } else if (path == "/api/dash/custom") {
        const std::filesystem::path cpath = osw::paths::user_data_dir() / "custom_dash.json";
        std::error_code ec;
        if (std::filesystem::is_regular_file(cpath, ec)) {
            std::ifstream cf(cpath, std::ios::binary);
            std::ostringstream ss;
            ss << cf.rdbuf();
            full = make_http_response(200, "OK", "application/json; charset=utf-8", ss.str());
        } else {
            full = make_http_response(200, "OK", "application/json; charset=utf-8", "{\"widgets\":[]}");
        }
    } else if (path == "/api/timing_pro") {
        std::string j_pro;
        { std::lock_guard<std::mutex> lk(mtx_); session_timing_.update(state_); j_pro = session_timing_.to_json(); }
        full = make_http_response(200, "OK", "application/json; charset=utf-8", j_pro);
    } else if (path == "/api/telemetry" || path == "/api/laps") {
        full = make_http_response(200, "OK", "application/json; charset=utf-8", build_telemetry_json());
    } else {
        std::string rel = (path == "/" || path.empty()) ? "livedash.html" : std::string(path.substr(1));
        if (rel.find("..") != std::string::npos || rel.find('\\') != std::string::npos) {
            full = make_http_response(403, "Forbidden", "text/plain; charset=utf-8", "Forbidden");
        } else {
            const std::filesystem::path target = web_dir_ / rel;
            std::error_code ec;
            if (std::filesystem::is_regular_file(target, ec)) {
                std::ifstream f(target, std::ios::binary);
                std::ostringstream ss;
                ss << f.rdbuf();
                full = make_http_response(200, "OK", content_type_for(target), ss.str());
            } else {
                full = make_http_response(404, "Not Found", "text/plain; charset=utf-8", "Not Found");
            }
        }
    }

#ifdef MSG_NOSIGNAL
    ::send(client_fd, full.data(), full.size(), MSG_NOSIGNAL);
#else
    ::send(client_fd, full.data(), static_cast<int>(full.size()), 0);
#endif
    close_sock(client_fd);
}

} // namespace osw
