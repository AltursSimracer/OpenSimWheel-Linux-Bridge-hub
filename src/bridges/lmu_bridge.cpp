#include <fstream>
#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#include <linux/joystick.h>
#endif
#include "osw/lmu_bridge.hpp"
#include "osw/f1_udp_protocol.hpp"
#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
#else
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #endif
#include <cstring>
#include <cmath>
#include <algorithm>
#include <sstream>

namespace osw {

LmuBridge::LmuBridge() : start_mono_(std::chrono::steady_clock::now()) {}

LmuBridge::~LmuBridge() {
    stop_rest_poller();
}

void LmuBridge::start_rest_poller() {
    if (rest_thread_.joinable()) return;
    rest_thread_ = std::jthread([this](std::stop_token st) { rest_poll_loop(st); });
}

void LmuBridge::stop_rest_poller() {
    if (rest_thread_.joinable()) {
        rest_thread_.request_stop();
        rest_thread_.join();
    }
}

static double extract_json_num(const std::string& obj, const std::string& key, double def_val = 0.0) {
    std::string needle = "\"" + key + "\":";
    size_t pos = obj.find(needle);
    if (pos == std::string::npos) return def_val;
    pos += needle.size();
    while (pos < obj.size() && (obj.at(pos) == ' ' || obj.at(pos) == '"')) ++pos;
    try {
        return std::stod(obj.substr(pos));
    } catch (...) {
        return def_val;
    }
}

static std::string extract_json_str(const std::string& obj, const std::string& key, const std::string& def_val = "") {
    std::string needle = "\"" + key + "\":\"";
    size_t pos = obj.find(needle);
    if (pos == std::string::npos) return def_val;
    pos += needle.size();
    size_t end = obj.find('"', pos);
    if (end == std::string::npos) return def_val;
    return obj.substr(pos, end - pos);
}

static bool extract_json_bool(const std::string& obj, const std::string& key) {
    std::string needle = "\"" + key + "\":true";
    return obj.find(needle) != std::string::npos;
}

static bool extract_balanced_object(const std::string& text, size_t open_brace_pos, std::string& out_obj, size_t& out_end_pos) {
    if (open_brace_pos == std::string::npos || open_brace_pos >= text.size() || text.at(open_brace_pos) != '{') {
        return false;
    }
    int depth = 0;
    bool in_str = false;
    bool esc = false;
    for (size_t i = open_brace_pos; i < text.size(); ++i) {
        char c = text.at(i);
        if (in_str) {
            if (esc) { esc = false; }
            else if (c == '\\') { esc = true; }
            else if (c == '"') { in_str = false; }
            continue;
        }
        if (c == '"') { in_str = true; }
        else if (c == '{') { depth++; }
        else if (c == '}') {
            depth--;
            if (depth == 0) {
                out_obj = text.substr(open_brace_pos, i - open_brace_pos + 1);
                out_end_pos = i;
                return true;
            }
        }
    }
    return false;
}

static bool extract_json_vec3(const std::string& obj, const std::string& key, double& x, double& y, double& z) {
    std::string needle = "\"" + key + "\":";
    size_t pos = obj.find(needle);
    if (pos == std::string::npos) return false;
    size_t brace = obj.find('{', pos + needle.size());
    if (brace == std::string::npos) return false;
    std::string sub;
    size_t end_pos = 0;
    if (!extract_balanced_object(obj, brace, sub, end_pos)) return false;
    x = extract_json_num(sub, "x", 0.0);
    y = extract_json_num(sub, "y", 0.0);
    z = extract_json_num(sub, "z", 0.0);
    return true;
}

void LmuBridge::rest_poll_loop(std::stop_token stoken) {
    while (!stoken.stop_requested()) {
#ifdef _WIN32
        SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0);
        if (s != INVALID_SOCKET) {
            DWORD tv_ms = 400;
            ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&tv_ms), sizeof(tv_ms));
            ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&tv_ms), sizeof(tv_ms));
#else
        int s = ::socket(AF_INET, SOCK_STREAM, 0);
        if (s >= 0) {
            timeval tv{0, 400000};
            ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
            ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif

            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(6397);
            ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

            if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
                const char* req = "GET /rest/watch/standings HTTP/1.1\r\nHost: localhost:6397\r\nConnection: close\r\n\r\n";
                ::send(s, req, std::strlen(req), 0);

                std::string resp;
                std::array<char, 2048> buf{};
                ssize_t n;
                while ((n = ::recv(s, buf.data(), buf.size(), 0)) > 0) {
                    resp.append(buf.data(), static_cast<size_t>(n));
                }

                size_t body_pos = resp.find("\r\n\r\n");
                if (body_pos != std::string::npos) {
                    std::string body = resp.substr(body_pos + 4);
                    std::vector<StandingsEntry> board;
                    double found_ve = 0.0;
                    bool found_atk = false;
                    int found_pos = 1;
                    std::string found_class = "";

                    struct VehSpatial {
                        int pos{99};
                        bool is_me{false};
                        bool in_pits{false};
                        bool has_pos{false};
                        double px{0.0}, py{0.0}, pz{0.0};
                        double vx{0.0}, vy{0.0}, vz{0.0};
                        double time_behind_next{0.0};
                    };
                    std::vector<VehSpatial> spatials;

                    size_t cursor = 0;
                    while ((cursor = body.find("\"driverName\"", cursor)) != std::string::npos) {
                        size_t obj_start = body.rfind('{', cursor);
                        if (obj_start == std::string::npos) break;
                        std::string car_obj;
                        size_t obj_end = 0;
                        if (!extract_balanced_object(body, obj_start, car_obj, obj_end)) break;

                        bool is_me = extract_json_bool(car_obj, "player") || extract_json_bool(car_obj, "focus");
                        int pos = static_cast<int>(extract_json_num(car_obj, "position", 99));

                        if (is_me) {
                            double ve = extract_json_num(car_obj, "veFraction", 0.0) * 100.0;
                            found_ve = std::round(std::clamp(ve, 0.0, 100.0) * 10.0) / 10.0;
                            found_atk = extract_json_num(car_obj, "timeRemaining", 0.0) > 0.0;
                            found_pos = std::max(1, pos);
                            found_class = extract_json_str(car_obj, "vehicleClass", "");
                        }

                        VehSpatial vs;
                        vs.pos = pos;
                        vs.is_me = is_me;
                        vs.in_pits = extract_json_bool(car_obj, "inPits") || extract_json_bool(car_obj, "pitting");
                        vs.time_behind_next = std::max(0.0, extract_json_num(car_obj, "timeBehindNext", 0.0));
                        vs.has_pos = extract_json_vec3(car_obj, "carPosition", vs.px, vs.py, vs.pz);
                        extract_json_vec3(car_obj, "carVelocity", vs.vx, vs.vy, vs.vz);
                        spatials.push_back(vs);

                        StandingsEntry entry;
                        entry.pos = pos;
                        entry.driver = extract_json_str(car_obj, "driverName", "Driver");
                        entry.car = extract_json_str(car_obj, "vehicleName", "");
                        entry.lap = static_cast<int>(extract_json_num(car_obj, "lapsCompleted", 0)) + 1;
                        entry.last_lap = std::max(0.0, extract_json_num(car_obj, "lastLapTime", 0.0));
                        entry.best_lap = std::max(0.0, extract_json_num(car_obj, "bestLapTime", 0.0));
                        board
.push_back(std::move(entry));

                        cursor = obj_end + 1;
                    }

                    std::sort(board.begin(), board.end(), [](const StandingsEntry& a, const StandingsEntry& b) {
                        return a.pos < b.pos;
                    });

                    int spot_l = 0, spot_r = 0;
                    double gap_ahead = 0.0, gap_behind = 0.0;
                    const VehSpatial* me_sp = nullptr;
                    for (const auto& sp : spatials) {
                        if (sp.is_me) { me_sp = &sp; break; }
                    }
                    if (me_sp) {
                        if (me_sp->pos > 1) gap_ahead = std::round(me_sp->time_behind_next * 100.0) / 100.0;
                        for (const auto& sp : spatials) {
                            if (sp.pos == me_sp->pos + 1) { gap_behind = std::round(sp.time_behind_next * 100.0) / 100.0; break; }
                        }
                        double v_mag = std::hypot(me_sp->vx, me_sp->vz);
                        if (me_sp->has_pos && !me_sp->in_pits && v_mag > 2.5) {
                            double fx = me_sp->vx / v_mag, fz = me_sp->vz / v_mag;
                            double rx = -fz, rz = fx;
                            for (const auto& other : spatials) {
                                if (other.is_me || !other.has_pos || other.in_pits) continue;
                                double dx = other.px - me_sp->px, dz = other.pz - me_sp->pz;
                                if (std::abs(other.py - me_sp->py) > 3.5) continue;
                                double abs_along = std::abs(dx * fx + dz * fz);
                                double side = dx * rx + dz * rz;
                                double abs_side = std::abs(side);
                                if (abs_along <= 9.5 && abs_side >= 1.1 && abs_side <= 4.3) {
                                    int lvl = (abs_along <= 5.4 && abs_side <= 3.3) ? 2 : 1;
                                    if (side < 0.0) spot_l = std::max(spot_l, lvl);
                                    else spot_r = std::max(spot_r, lvl);
                                }
                            }
                        }
                    }
                    std::lock_guard<std::mutex> lk(rest_mtx_);
                    rest_ve_pct_ = found_ve;
                    rest_attack_active_ = found_atk;
                    rest_pos_ = found_pos;
                    rest_spotter_left_ = spot_l;
                    rest_spotter_right_ = spot_r;
                    rest_gap_ahead_ = gap_ahead;
                    rest_gap_behind_ = gap_behind;
                    if (!found_class.empty()) rest_car_class_ = found_class;
                    rest_standings_ = std::move(board);
                }
            }
#ifdef _WIN32
            ::closesocket(s);
#else
            ::close(s);
#endif
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

#ifndef _WIN32
static void read_usb_3pedals(double& out_thr, double& out_brk, double& out_clt) {
    static int p_fd = -1;
    static double raw_ax[3] = {0.0, 0.0, 0.0};
    static double rest_ax[3] = {0.0, 0.0, 0.0};
    static bool rest_init[3] = {false, false, false};
    static auto last_scan = std::chrono::steady_clock::now() - std::chrono::seconds(10);
    auto now = std::chrono::steady_clock::now();
    if (p_fd < 0 && std::chrono::duration_cast<std::chrono::seconds>(now - last_scan).count() >= 2) {
        last_scan = now;
        for (int i = 0; i < 8; ++i) {
            std::ifstream nf("/sys/class/input/js" + std::to_string(i) + "/device/name");
            std::string nm;
            if (nf && std::getline(nf, nm)) {
                if (nm.find("Pedal") != std::string::npos || nm.find("pedal") != std::string::npos ||
                    nm.find("Thrustmaster") != std::string::npos || nm.find("T-LCM") != std::string::npos ||
                    nm.find("Fanatec") != std::string::npos || nm.find("Heusinkveld") != std::string::npos ||
                    nm.find("Moza") != std::string::npos || nm.find("Simagic") != std::string::npos ||
                    nm.find("PXN") != std::string::npos) {
                    int fd = ::open(("/dev/input/js" + std::to_string(i)).c_str(), O_RDONLY | O_NONBLOCK);
                    if (fd >= 0) {
                        p_fd = fd;
                        rest_init[0] = rest_init[1] = rest_init[2] = false;
                        break;
                    }
                }
            }
        }
    }
    if (p_fd >= 0) {
        struct js_event ev{};
        while (true) {
            ssize_t n = ::read(p_fd, &ev, sizeof(ev));
            if (n == sizeof(ev)) {
                if ((ev.type & ~JS_EVENT_INIT) == JS_EVENT_AXIS && ev.number < 3) {
                    double v = static_cast<double>(ev.value) / 32767.0;
                    if (!rest_init[ev.number]) { rest_ax[ev.number] = v; rest_init[ev.number] = true; }
                    double span = (rest_ax[ev.number] > 0.3) ? (rest_ax[ev.number] + 1.0) : (1.0 - rest_ax[ev.number]);
                    double pct = std::abs(v - rest_ax[ev.number]) / std::max(0.5, span) * 100.0;
                    raw_ax[ev.number] = std::clamp(pct, 0.0, 100.0);
                }
            } else {
                if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                    ::close(p_fd); p_fd = -1;
                    raw_ax[0] = raw_ax[1] = raw_ax[2] = 0.0;
                }
                break;
            }
        }
    }
    out_thr = raw_ax[0];
    out_brk = raw_ax[1];
    out_clt = raw_ax[2];
}
#endif

void LmuBridge::process_packet(const uint8_t* data, size_t len,
                               const UdpSocket& out_sock,
                               const std::string& ip_display,
                               uint16_t porta_display,
                               DashState& dash_state,
                               std::mutex& dash_mtx,
                               MultiProtocolRouter& router) {
    start_rest_poller();
    if (!data || len < sizeof(LmuIncomingPacket)) return;

    LmuIncomingPacket pkt{};
    std::memcpy(&pkt, data, sizeof(LmuIncomingPacket));

    auto now_sys = std::chrono::system_clock::now();
    double tempo = std::chrono::duration<double>(now_sys.time_since_epoch()).count();
    float session_time = std::chrono::duration<float>(std::chrono::steady_clock::now() - start_mono_).count();

    int rpm = std::clamp(static_cast<int>(std::round(pkt.rpm_raw)), 0, 22000);
    int max_rpm = (pkt.max_rpm_raw > 2000.0) ? std::max(6500, static_cast<int>(std::round(pkt.max_rpm_raw))) : 8500;
    int speed_kmh = std::clamp(static_cast<int>(std::round(pkt.speed_raw)), 0, 420);
    int gear_display = std::clamp(static_cast<int>(std::round(pkt.gear_raw)), -1, 9);
    int idle_rpm = std::max(1800, static_cast<int>(max_rpm * 0.45));
    int shift_rpm = std::max(idle_rpm + 1200, static_cast<int>(max_rpm * 0.96));
    bool in_fuorigiri = (rpm >= shift_rpm && rpm > 2500);
    bool blink_on = (static_cast<int>(tempo * 14.0) % 2 == 0);
    int led_pct = 0;
    uint16_t led_bits = 0;

    if (rpm <= idle_rpm) { led_pct = 0; led_bits = 0; }
    else if (in_fuorigiri) { led_pct = blink_on ? 100 : 0; led_bits = blink_on ? 0x7FFF : 0; }
    else {
        int span = std::max(1, shift_rpm - idle_rpm);
        led_pct = std::clamp(static_cast<int>(std::round(((rpm - idle_rpm) / static_cast<double>(span)) * 99.0)), 1, 99);
        int num_leds = static_cast<int>(std::round((led_pct / 100.0) * 15.0));
        led_bits = (num_leds > 0) ? static_cast<uint16_t>((1 << num_leds) - 1) : 0;
    }

    std::array<double, 4> press_psi{pkt.wheels.at(0), pkt.wheels.at(5), pkt.wheels.at(10), pkt.wheels.at(15)};
    std::array<double, 3> imo_fl{pkt.wheels.at(3), pkt.wheels.at(2), pkt.wheels.at(1)};
    std::array<double, 3> imo_fr{pkt.wheels.at(6), pkt.wheels.at(7), pkt.wheels.at(8)};
    std::array<double, 3> imo_rl{pkt.wheels.at(13), pkt.wheels.at(12), pkt.wheels.at(11)};
    std::array<double, 3> imo_rr{pkt.wheels.at(16), pkt.wheels.at(17), pkt.wheels.at(18)};
    std::array<double, 4> wear_rem{pkt.wheels.at(4), pkt.wheels.at(9), pkt.wheels.at(14), pkt.wheels.at(19)};

    double s_fl = std::round(((imo_fl.at(0) + imo_fl.at(1) + imo_fl.at(2)) / 3.0) * 10.0) / 10.0;
    double s_fr = std::round(((imo_fr.at(0) + imo_fr.at(1) + imo_fr.at(2)) / 3.0) * 10.0) / 10.0;
    double s_rl = std::round(((imo_rl.at(0) + imo_rl.at(1) + imo_rl.at(2)) / 3.0) * 10.0) / 10.0;
    double s_rr = std::round(((imo_rr.at(0) + imo_rr.at(1) + imo_rr.at(2)) / 3.0) * 10.0) / 10.0;

    double ers_pct = 0.0;
    if (pkt.bat_frac >= 0.0 && pkt.bat_frac <= 1.001) ers_pct = std::round(pkt.bat_frac * 1000.0) / 10.0;
    else if (pkt.soc_pct > 0.0f && pkt.soc_pct <= 100.0f) ers_pct = std::round(pkt.soc_pct * 10.0) / 10.0;

    double rest_ve = 0.0, rest_gap_a = 0.0, rest_gap_b = 0.0;
    bool rest_atk = false;
    int rest_pos = 1, rest_spot_l = 0, rest_spot_r = 0;
    std::string rest_cls;
    std::vector<StandingsEntry> rest_standings;
    {
        std::lock_guard<std::mutex> lk(rest_mtx_);
        rest_ve = rest_ve_pct_; rest_atk = rest_attack_active_; rest_pos = rest_pos_;
        rest_spot_l = rest_spotter_left_; rest_spot_r = rest_spotter_right_;
        rest_gap_a = rest_gap_ahead_; rest_gap_b = rest_gap_behind_;
        rest_cls = rest_car_class_; rest_standings = rest_standings_;
    }
    if (ers_pct <= 0.0 && rest_ve > 0.0) ers_pct = rest_ve;
    int ers_active = (pkt.boost_state == 2 || pkt.boost_tq > 5.0 || rest_atk) ? 1 : 0;
    int ers_charging = (pkt.boost_state == 3 || pkt.boost_tq < -5.0) ? 1 : 0;
    if (prev_ers_ >= 0.0 && ers_pct > 0.0 && ers_active == 0 && ers_charging == 0) {
        if (ers_pct < prev_ers_ - 0.008) ers_active = 1;
        else if (ers_pct > prev_ers_ + 0.008) ers_charging = 1;
    }
    prev_ers_ = ers_pct;
    int ers_mode = (pkt.boost_state >= 10) ? (pkt.boost_state - 10) : (ers_active ? 2 : (ers_pct > 0.0 ? 1 : 0));
    double front_bias = (pkt.rear_bias >= 0.15 && pkt.rear_bias <= 0.85) ? std::round((1.0 - pkt.rear_bias) * 1000.0) / 10.0 : 58.0;
    std::string flag_str = ((pkt.yellow_state >= 1 && pkt.yellow_state <= 4) || pkt.max_sec_flag == 1) ? "yellow" : "none";
    double fuel_val = std::round(std::max(0.0, pkt.fuel_l) * 10.0) / 10.0;
    double fuel_cap_val = (pkt.fuel_cap > 1.0) ? (std::round(pkt.fuel_cap * 10.0) / 10.0) : 100.0;
    double fuel_laps = (fuel_val > 0.1) ? (std::round((fuel_val / 2.6) * 10.0) / 10.0) : 0.0;
    int eng_t = std::clamp(static_cast<int>(std::round(pkt.water_t)), 0, 250);

    DashState snapshot;
    {
        std::lock_guard<std::mutex> lk(dash_mtx);
        dash_state.sim = "Le Mans Ultimate";
        if (!rest_cls.empty()) dash_state.car_class = rest_cls;
        dash_state.rpm = rpm; dash_state.max_rpm = max_rpm; dash_state.speed = speed_kmh;
        dash_state.gear = (gear_display == -1) ? "R" : ((gear_display == 0) ? "N" : std::to_string(gear_display));
        dash_state.led_pct = led_pct; dash_state.fuel = fuel_val; dash_state.fuel_cap = fuel_cap_val; dash_state.fuel_laps = fuel_laps;
        dash_state.tc = pkt.tc_val; dash_state.abs = pkt.abs_val; dash_state.bias = front_bias; dash_state.brake_bias = front_bias;
        dash_state.flag = flag_str; dash_state.ers = ers_pct; dash_state.ers_active = ers_active; dash_state.ers_charging = ers_charging; dash_state.ers_mode = ers_mode;
        dash_state.drs = (pkt.flap_act > 0) ? 1 : 0; dash_state.drs_avail = (pkt.flap_leg == 2) ? 1 : 0; dash_state.engine_temp = eng_t;
        dash_state.spotter_left = rest_spot_l; dash_state.spotter_right = rest_spot_r;
        dash_state.gap_ahead = rest_gap_a; dash_state.gap_behind = rest_gap_b;
        dash_state.tyre_fl = s_fl; dash_state.tyre_fr = s_fr; dash_state.tyre_rl = s_rl; dash_state.tyre_rr = s_rr;
        dash_state.has_imo = true; dash_state.tyre_fl_imo = imo_fl; dash_state.tyre_fr_imo = imo_fr; dash_state.tyre_rl_imo = imo_rl; dash_state.tyre_rr_imo = imo_rr;
        dash_state.tyre_press = press_psi; dash_state.tyre_wear = wear_rem;
        if (len >= sizeof(LmuIncomingPacket) + 16) {
            float b4[4]{};
            std::memcpy(b4, data + sizeof(LmuIncomingPacket), 16);
            if (b4[0] > 5.0f && b4[0] < 2000.0f) dash_state.brake_fl = std::round(b4[0] * 10.0) / 10.0;
            if (b4[1] > 5.0f && b4[1] < 2000.0f) dash_state.brake_fr = std::round(b4[1] * 10.0) / 10.0;
            if (b4[2] > 5.0f && b4[2] < 2000.0f) dash_state.brake_rl = std::round(b4[2] * 10.0) / 10.0;
            if (b4[3] > 5.0f && b4[3] < 2000.0f) dash_state.brake_rr = std::round(b4[3] * 10.0) / 10.0;
        }
        double sim_thr = 0.0, sim_brk = 0.0, sim_clt = 0.0;
        if (len >= sizeof(LmuIncomingPacket) + 28) {
            float p3[3]{};
            std::memcpy(p3, data + sizeof(LmuIncomingPacket) + 16, 12);
            if (p3[0] >= 0.0f && p3[0] <= 100.5f) sim_thr = std::round(p3[0] * 10.0) / 10.0;
            if (p3[1] >= 0.0f && p3[1] <= 100.5f) sim_brk = std::round(p3[1] * 10.0) / 10.0;
            if (p3[2] >= 0.0f && p3[2] <= 100.5f) sim_clt = std::round(p3[2] * 10.0) / 10.0;
        }
        dash_state.best_lap = std::max(0.0, std::round(pkt.best_lap * 1000.0) / 1000.0);
        dash_state.last_lap = std::max(0.0, std::round(pkt.last_lap * 1000.0) / 1000.0);
        dash_state.lap = std::max(1, static_cast<int>(pkt.current_lap));
        dash_state.lap_dist = std::max(0.0, pkt.lap_dist);
        dash_state.lap_valid = true;
        dash_state.pos = std::max(1, rest_pos);
        dash_state.standings = std::move(rest_standings);
        double usb_thr = 0.0, usb_brk = 0.0, usb_clt = 0.0;
#ifndef _WIN32
        read_usb_3pedals(usb_thr, usb_brk, usb_clt);
#endif
        dash_state.throttle = (sim_thr > 0.0 || usb_thr <= 0.0) ? sim_thr : usb_thr;
        dash_state.brake    = (sim_brk > 0.0 || usb_brk <= 0.0) ? sim_brk : usb_brk;
        dash_state.clutch   = (sim_clt > 0.0 || usb_clt <= 0.0) ? sim_clt : usb_clt;
        dash_state.packets += 1;
        dash_state.last_ts = tempo;

        hz_counter_ += 1;
        if (hz_timer_ <= 0.0) hz_timer_ = tempo;
        if (tempo - hz_timer_ >= 1.0) {
            dash_state.hz = hz_counter_ / (tempo - hz_timer_);
            hz_counter_ = 0;
            hz_timer_ = tempo;
        }
        snapshot = dash_state;
    }

    auto u8 = [](double v) -> uint8_t { return static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(v)), 0, 255)); };
    frame_id_ = (frame_id_ + 1) & 0xFFFFFFFF;
    std::vector<std::vector<uint8_t>> pkts;

    f1udp::PacketCarTelemetryData p6{};
    p6.m_header.m_packetId = 6; p6.m_header.m_sessionTime = session_time; p6.m_header.m_frameIdentifier = frame_id_;
    p6.m_carTelemetryData.m_speed = static_cast<uint16_t>(speed_kmh); p6.m_carTelemetryData.m_throttle = 1.0f;
    p6.m_carTelemetryData.m_gear = static_cast<int8_t>(gear_display); p6.m_carTelemetryData.m_engineRPM = static_cast<uint16_t>(rpm);
    p6.m_carTelemetryData.m_revLightsPercent = static_cast<uint8_t>(led_pct); p6.m_carTelemetryData.m_revLightsBitValue = led_bits;
    p6.m_carTelemetryData.m_tyresSurfaceTemperature = {u8(s_rl), u8(s_rr), u8(s_fl), u8(s_fr)};
    p6.m_carTelemetryData.m_tyresInnerTemperature = {u8(s_rl), u8(s_rr), u8(s_fl), u8(s_fr)};
    p6.m_carTelemetryData.m_engineTemperature = static_cast<uint16_t>(eng_t);
    p6.m_carTelemetryData.m_tyresPressure = {static_cast<float>(press_psi.at(2)), static_cast<float>(press_psi.at(3)), static_cast<float>(press_psi.at(0)), static_cast<float>(press_psi.at(1))};
    pkts.push_back(f1udp::to_bytes(p6));

    if (tempo - last_slow_ts_ >= 0.1) {
        last_slow_ts_ = tempo;
        f1udp::PacketMotionData p0{}; p0.m_header.m_packetId = 0; p0.m_header.m_sessionTime = session_time; p0.m_header.m_frameIdentifier = frame_id_;
        f1udp::PacketSessionData p1{}; p1.m_header.m_packetId = 1; p1.m_header.m_sessionTime = session_time; p1.m_header.m_frameIdentifier = frame_id_; p1.m_sessionType = 10; p1.m_formula = 0;
        f1udp::PacketLapData p2{}; p2.m_header.m_packetId = 2; p2.m_header.m_sessionTime = session_time; p2.m_header.m_frameIdentifier = frame_id_;
        p2.m_payload.at(34) = static_cast<uint8_t>(std::max(1, static_cast<int>(pkt.place))); p2.m_payload.at(35) = static_cast<uint8_t>(std::max(1, static_cast<int>(pkt.current_lap)));
        p2.m_payload.at(36) = 0; p2.m_payload.at(37) = 1; p2.m_payload.at(41) = 0; p2.m_payload.at(42) = 0; p2.m_payload.at(43) = 2; p2.m_payload.at(44) = 4; p2.m_payload.at(45) = 2;
        f1udp::PacketCarStatusData p7{}; p7.m_header.m_packetId = 7; p7.m_header.m_sessionTime = session_time; p7.m_header.m_frameIdentifier = frame_id_;
        p7.m_carStatusData.m_tractionControl = (pkt.tc_val == 0) ? 0 : (pkt.tc_val <= 4 ? 1 : 2); p7.m_carStatusData.m_antiLockBrakes = (pkt.abs_val > 0) ? 1 : 0; p7.m_carStatusData.m_fuelMix = 1;
        p7.m_carStatusData.m_frontBrakeBias = static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(front_bias)), 20, 90));
        p7.m_carStatusData.m_fuelInTank = static_cast<float>((fuel_val > 0.1) ? fuel_val : 45.0); p7.m_carStatusData.m_fuelCapacity = static_cast<float>(fuel_cap_val);
        p7.m_carStatusData.m_fuelRemainingLaps = static_cast<float>((fuel_laps > 0.1) ? fuel_laps : 15.0);
        p7.m_carStatusData.m_maxRPM = static_cast<uint16_t>(shift_rpm); p7.m_carStatusData.m_idleRPM = static_cast<uint16_t>(idle_rpm); p7.m_carStatusData.m_maxGears = 8;
        int8_t fia_flag = (in_fuorigiri && (static_cast<int>(tempo * 20.0) % 2 == 0)) ? 2 : (flag_str == "yellow" ? 3 : 0);
        float ers_joules = static_cast<float>(std::clamp((ers_pct / 100.0) * 4000000.0, 0.0, 4000000.0));
        uint8_t sf_ers_mode = ers_active ? 3 : (ers_charging ? 1 : (ers_pct > 0.5 ? 2 : 0));
        p7.m_carStatusData.m_vehicleFiaFlags = fia_flag; p7.m_carStatusData.m_ersStoreEnergy = ers_joules; p7.m_carStatusData.m_ersDeployMode = sf_ers_mode;
        p7.m_carStatusData.m_ersHarvestedThisLapMGUK = ers_charging ? 500000.0f : 0.0f; p7.m_carStatusData.m_ersHarvestedThisLapMGUH = 0.0f; p7.m_carStatusData.m_ersDeployedThisLap = ers_active ? 500000.0f : 0.0f;
        pkts.push_back(f1udp::to_bytes(p0)); pkts.push_back(f1udp::to_bytes(p2)); pkts.push_back(f1udp::to_bytes(p1)); pkts.push_back(f1udp::to_bytes(p7));
    }
    router.send_frame(out_sock, ip_display, porta_display, snapshot, pkts);
}

} // namespace osw
