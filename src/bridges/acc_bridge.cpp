#include "osw/acc_bridge.hpp"
#include "osw/f1_udp_protocol.hpp"
#include <cstring>
#include <cmath>
#include <algorithm>
#include <numeric>

namespace osw {

template <typename T>
static T read_unaligned(const uint8_t* ptr, size_t offset) {
    T val{};
    std::memcpy(&val, ptr + offset, sizeof(T));
    return val;
}

AccBridge::AccBridge() : start_mono_(std::chrono::steady_clock::now()) {}

void AccBridge::send_handshake(const UdpSocket& sock, uint16_t acc_port, const std::string& target_ip) {
    std::vector<uint8_t> buf;
    buf.push_back(1);
    buf.push_back(4);

    auto append_str = [&](const std::string& s) {
        uint16_t len = static_cast<uint16_t>(s.size());
        buf.push_back(static_cast<uint8_t>(len & 0xFF));
        buf.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
        buf.insert(buf.end(), s.begin(), s.end());
    };

    append_str("OSW_Bridge");
    append_str("asd");

    int32_t interval_ms = 16;
    std::array<uint8_t, 4> iv_bytes{};
    std::memcpy(iv_bytes.data(), &interval_ms, 4);
    buf.insert(buf.end(), iv_bytes.begin(), iv_bytes.end());

    buf.push_back(0);
    buf.push_back(0);

    sock.send_to(buf, target_ip, acc_port);
    if (target_ip != "127.0.0.1") {
        sock.send_to(buf, "127.0.0.1", acc_port);
    }
}

void AccBridge::poll_shm_socket() {
    if (!shm_bound_) {
        if (shm_sock_.bind("127.0.0.1", 9001)) {
            shm_sock_.set_non_blocking(true);
            shm_bound_ = true;
        } else {
            return;
        }
    }

    std::array<uint8_t, 256> pkt{};
    while (true) {
        int n = shm_sock_.recv_from(pkt.data(), pkt.size());
        if (n <= 0) break;
        if (n >= 40 && std::memcmp(pkt.data(), "ACCS", 4) == 0) {
            int32_t rpms = read_unaligned<int32_t>(pkt.data(), 4);
            int32_t max_rpm = read_unaligned<int32_t>(pkt.data(), 8);
            int32_t gear = read_unaligned<int32_t>(pkt.data(), 12);
            float speed_kmh = read_unaligned<float>(pkt.data(), 16);
            float fuel = read_unaligned<float>(pkt.data(), 20);
            float t_fl = read_unaligned<float>(pkt.data(), 24);
            float t_fr = read_unaligned<float>(pkt.data(), 28);
            float t_rl = read_unaligned<float>(pkt.data(), 32);
            float t_rr = read_unaligned<float>(pkt.data(), 36);

            if (rpms >= 0 && rpms <= 18000) shm_rpm_ = rpms;
            if (max_rpm >= 5000 && max_rpm <= 18000) shm_max_rpm_ = max_rpm;
            shm_gear_ = gear;
            shm_speed_ = std::clamp(static_cast<int>(std::round(speed_kmh)), 0, 450);
            if (fuel >= 0.0f && fuel <= 200.0f) shm_fuel_ = fuel;

            int fl_f = ema_main_.filter(0, t_fl, 75.0);
            int fr_f = ema_main_.filter(1, t_fr, 75.0);
            int rl_f = ema_main_.filter(2, t_rl, 75.0);
            int rr_f = ema_main_.filter(3, t_rr, 75.0);
            shm_tyres_ = {fl_f, fr_f, rl_f, rr_f};

            if (n >= 72) {
                float pf1 = read_unaligned<float>(pkt.data(), 40);
                float pf2 = read_unaligned<float>(pkt.data(), 44);
                float pf3 = read_unaligned<float>(pkt.data(), 48);
                float pf4 = read_unaligned<float>(pkt.data(), 52);
                float wf1 = read_unaligned<float>(pkt.data(), 56);
                float wf2 = read_unaligned<float>(pkt.data(), 60);
                float wf3 = read_unaligned<float>(pkt.data(), 64);
                float wf4 = read_unaligned<float>(pkt.data(), 68);

                shm_press_ = {
                    (pf1 >= 5.0f && pf1 <= 60.0f) ? std::round(pf1 * 10.0) / 10.0 : 0.0,
                    (pf2 >= 5.0f && pf2 <= 60.0f) ? std::round(pf2 * 10.0) / 10.0 : 0.0,
                    (pf3 >= 5.0f && pf3 <= 60.0f) ? std::round(pf3 * 10.0) / 10.0 : 0.0,
                    (pf4 >= 5.0f && pf4 <= 60.0f) ? std::round(pf4 * 10.0) / 10.0 : 0.0
                };

                auto norm_life = [](float w) -> int {
                    if (w >= 0.0f && w <= 1.0f) return std::clamp(static_cast<int>(std::round((1.0f - w) * 100.0f)), 0, 100);
                    if (w > 1.0f && w <= 100.0f) return std::clamp(static_cast<int>(std::round(w)), 0, 100);
                    return 100;
                };
                shm_wear_ = {norm_life(wf1), norm_life(wf2), norm_life(wf3), norm_life(wf4)};
            }

            if (n >= 84) {
                int32_t tc_v = read_unaligned<int32_t>(pkt.data(), 72);
                int32_t abs_v = read_unaligned<int32_t>(pkt.data(), 76);
                float bb_raw = read_unaligned<float>(pkt.data(), 80);
                shm_tc_ = std::max(0, tc_v);
                shm_abs_ = std::max(0, abs_v);
                if (bb_raw >= 0.2f && bb_raw <= 0.9f) shm_bb_ = std::round(bb_raw * 1000.0) / 10.0;
                else if (bb_raw >= 20.0f && bb_raw <= 90.0f) shm_bb_ = std::round(bb_raw * 10.0) / 10.0;
                else shm_bb_ = 0.0;

                if (n >= 136) {
                    int32_t flag_id = read_unaligned<int32_t>(pkt.data(), 132);
                    if (flag_id == 1) shm_flag_ = "blue";
                    else if (flag_id == 2) shm_flag_ = "yellow";
                    else if (flag_id == 4) shm_flag_ = "white";
                    else if (flag_id == 5) shm_flag_ = "checkered";
                    else if (flag_id == 6) shm_flag_ = "green";
                    else shm_flag_ = "none";
                }
                if (n >= 140) {
                    float wt_v = read_unaligned<float>(pkt.data(), 136);
                    if (wt_v > 10.0f && wt_v < 180.0f) {
                        shm_engine_temp_ = static_cast<int>(std::round(wt_v));
                    }
                }
                if (n >= 156) {
                    for (size_t bi = 0; bi < 4; ++bi) {
                        float bv = read_unaligned<float>(pkt.data(), 140 + bi * 4);
                        if (bv > 5.0f && bv < 2000.0f) shm_brakes_.at(bi) = std::round(bv * 10.0) / 10.0;
                    }
                }
            }

            if (n >= 132) {
                std::array<float, 12> imo_raw{};
                bool any_valid = false;
                for (size_t i = 0; i < 12; ++i) {
                    imo_raw.at(i) = read_unaligned<float>(pkt.data(), 84 + i * 4);
                    if (imo_raw.at(i) > 0.5f && imo_raw.at(i) < 180.0f) any_valid = true;
                }
                if (any_valid) {
                    shm_has_imo_ = true;
                    shm_imo_.at(0) = {static_cast<double>(ema_inner_.filter(0, imo_raw.at(0), fl_f)),
                                      static_cast<double>(ema_mid_.filter(0, imo_raw.at(1), fl_f)),
                                      static_cast<double>(ema_outer_.filter(0, imo_raw.at(2), fl_f))};
                    shm_imo_.at(1) = {static_cast<double>(ema_inner_.filter(1, imo_raw.at(3), fr_f)),
                                      static_cast<double>(ema_mid_.filter(1, imo_raw.at(4), fr_f)),
                                      static_cast<double>(ema_outer_.filter(1, imo_raw.at(5), fr_f))};
                    shm_imo_.at(2) = {static_cast<double>(ema_inner_.filter(2, imo_raw.at(6), rl_f)),
                                      static_cast<double>(ema_mid_.filter(2, imo_raw.at(7), rl_f)),
                                      static_cast<double>(ema_outer_.filter(2, imo_raw.at(8), rl_f))};
                    shm_imo_.at(3) = {static_cast<double>(ema_inner_.filter(3, imo_raw.at(9), rr_f)),
                                      static_cast<double>(ema_mid_.filter(3, imo_raw.at(10), rr_f)),
                                      static_cast<double>(ema_outer_.filter(3, imo_raw.at(11), rr_f))};
                } else {
                    shm_has_imo_ = false;
                }
            } else {
                shm_has_imo_ = false;
            }

            shm_ts_ = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
        }
    }
}

static size_t parse_lap_info(const uint8_t* data, size_t len, size_t off, int32_t& lap_ms, std::vector<int32_t>& splits) {
    splits.clear();
    lap_ms = 0;
    if (off + 9 > len) return len;
    lap_ms = read_unaligned<int32_t>(data, off);
    uint8_t split_cnt = *(data + off + 8);
    off += 9;
    for (uint8_t i = 0; i < split_cnt; ++i) {
        if (off + 4 <= len) {
            int32_t sp = read_unaligned<int32_t>(data, off);
            splits.push_back((sp > 0 && sp < 600000) ? sp : 0);
            off += 4;
        }
    }
    off += 4;
    return off;
}

void AccBridge::process_packet(const uint8_t* data, size_t len,
                               const UdpSocket& out_sock,
                               const std::string& ip_display,
                               uint16_t porta_display,
                               DashState& dash_state,
                               std::mutex& dash_mtx,
                               MultiProtocolRouter& router) {
    double tempo = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    float session_time = std::chrono::duration<float>(std::chrono::steady_clock::now() - start_mono_).count();

    poll_shm_socket();
    if (data && len >= 84 && std::memcmp(data, "ACCS", 4) == 0) {
        int32_t rpms = read_unaligned<int32_t>(data, 4);
        int32_t max_rpm = read_unaligned<int32_t>(data, 8);
        int32_t gear = read_unaligned<int32_t>(data, 12);
        float speed_kmh = read_unaligned<float>(data, 16);
        float fuel = read_unaligned<float>(data, 20);
        int32_t tc = read_unaligned<int32_t>(data, 72);
        int32_t abs_v = read_unaligned<int32_t>(data, 76);
        float bb = read_unaligned<float>(data, 80);

        DashState snapshot{};
        snapshot.rpm = std::clamp(rpms, 0, 18000);
        snapshot.max_rpm = (max_rpm > 1000) ? max_rpm : 8200;
        snapshot.speed = std::clamp(static_cast<int>(std::round(speed_kmh)), 0, 450);
        if (gear == 0) snapshot.gear = "R";
        else if (gear == 1) snapshot.gear = "N";
        else snapshot.gear = std::to_string(gear - 1);
        snapshot.fuel = fuel;
        snapshot.tc = tc;
        snapshot.abs = abs_v;
        snapshot.brake_bias = bb;
        {
            std::lock_guard<std::mutex> lk(dash_mtx);
            dash_state = snapshot;
        }
        std::vector<std::vector<uint8_t>> empty_pkts;
        router.send_frame(out_sock, ip_display, porta_display, snapshot, empty_pkts);
        return;
    }
    if (!data || len < 2) {
        if (shm_rpm_ > 0 || (tempo - shm_ts_) < 2.0) {
            DashState snapshot;
            {
                std::lock_guard<std::mutex> lk(dash_mtx);
                dash_state.sim = "Assetto Corsa Competizione";
                dash_state.rpm = shm_rpm_;
                dash_state.max_rpm = (shm_max_rpm_ > 1000) ? shm_max_rpm_ : 8200;
                dash_state.speed = shm_speed_;
                if (shm_gear_ == 0) dash_state.gear = "R";
                else if (shm_gear_ == 1) dash_state.gear = "N";
                else dash_state.gear = std::to_string(shm_gear_ - 1);
                dash_state.fuel = shm_fuel_;
                dash_state.tc = shm_tc_;
                dash_state.abs = shm_abs_;
                dash_state.bias = shm_bb_;
                dash_state.brake_bias = shm_bb_;
                dash_state.flag = shm_flag_;
                dash_state.engine_temp = shm_engine_temp_;
                dash_state.brake_fl = shm_brakes_.at(0);
                dash_state.brake_fr = shm_brakes_.at(1);
                dash_state.brake_rl = shm_brakes_.at(2);
                dash_state.brake_rr = shm_brakes_.at(3);
                dash_state.tyre_fl = shm_tyres_.at(0);
                dash_state.tyre_fr = shm_tyres_.at(1);
                dash_state.tyre_rl = shm_tyres_.at(2);
                dash_state.tyre_rr = shm_tyres_.at(3);
                dash_state.has_imo = shm_has_imo_;
                if (shm_has_imo_) {
                    dash_state.tyre_fl_imo = shm_imo_.at(0);
                    dash_state.tyre_fr_imo = shm_imo_.at(1);
                    dash_state.tyre_rl_imo = shm_imo_.at(2);
                    dash_state.tyre_rr_imo = shm_imo_.at(3);
                }
                dash_state.tyre_press = shm_press_;
                dash_state.tyre_wear = {static_cast<double>(shm_wear_.at(0)), static_cast<double>(shm_wear_.at(1)),
                                        static_cast<double>(shm_wear_.at(2)), static_cast<double>(shm_wear_.at(3))};
                dash_state.packets += 1;
                dash_state.last_ts = tempo;
                snapshot = dash_state;
            }
            std::vector<std::vector<uint8_t>> empty_pkts;
            router.send_frame(out_sock, ip_display, porta_display, snapshot, empty_pkts);
        }
        return;
    }
    last_rx_ts_ = tempo;
    uint8_t msg_type = *data;

    if (msg_type == 1 && len >= 6) {
        int32_t cid = read_unaligned<int32_t>(data, 1);
        uint8_t ok = *(data + 5);
        if (ok) conn_id_ = cid;
    } else if (msg_type == 2 && len >= 30) {
        int32_t focused = read_unaligned<int32_t>(data, 15);
        if (focused >= 0) player_car_ = focused;
        size_t off = 19;
        for (int i = 0; i < 3; ++i) {
            if (off + 2 <= len) {
                uint16_t slen = read_unaligned<uint16_t>(data, off);
                off += 2 + slen;
            }
        }
        if (off + 16 <= len) {
            air_temp_ = std::clamp(static_cast<int>(*(data + off + 11)), -10, 80);
            track_temp_ = std::clamp(static_cast<int>(*(data + off + 12)), -10, 90);
        }
    } else if (msg_type == 3 && len >= 38) {
        uint16_t car_idx = read_unaligned<uint16_t>(data, 1);
        uint8_t gear_raw = *(data + 6);
        if (player_car_ == -1) player_car_ = car_idx;
        if (car_idx != player_car_) return;

        int gear_display = 0;
        std::string gear_str = "N";
        if (gear_raw == 0) {
            gear_display = -1;
            gear_str = "R";
        } else if (gear_raw == 1) {
            gear_display = 0;
            gear_str = "N";
        } else {
            gear_display = std::clamp(gear_raw - 1, 1, 8);
            gear_str = std::to_string(gear_display);
        }

        uint16_t speed_raw = read_unaligned<uint16_t>(data, 20);
        uint16_t pos = read_unaligned<uint16_t>(data, 22);
        float spline_pos = read_unaligned<float>(data, 28);
        uint16_t laps = read_unaligned<uint16_t>(data, 32);

        int speed_kmh = std::clamp(static_cast<int>(speed_raw), 0, 360);
        int current_lap = static_cast<int>(laps) + 1;
        double lap_progress = std::clamp(static_cast<double>(spline_pos), 0.0, 1.0);

        size_t off = 38;
        int32_t best_ms = 0, last_ms = 0, curr_ms = 0;
        std::vector<int32_t> best_splits, last_splits, curr_splits;
        off = parse_lap_info(data, len, off, best_ms, best_splits);
        off = parse_lap_info(data, len, off, last_ms, last_splits);
        off = parse_lap_info(data, len, off, curr_ms, curr_splits);

        int rpm = 0;
        int max_rpm = 8200;
        double fuel_l = 0.0;
        int t_fl = 26, t_fr = 26, t_rl = 26, t_rr = 26;
        bool has_real_imo = false;
        bool in_pausa = true;

        if ((tempo - shm_ts_) < 1.0) {
            rpm = shm_rpm_;
            max_rpm = shm_max_rpm_;
            fuel_l = shm_fuel_;
            t_fl = shm_tyres_.at(0);
            t_fr = shm_tyres_.at(1);
            t_rl = shm_tyres_.at(2);
            t_rr = shm_tyres_.at(3);
            has_real_imo = shm_has_imo_;
            in_pausa = (rpm == 0);
        } else {
            int fb = std::clamp(track_temp_, 15, 45);
            t_fl = t_fr = t_rl = t_rr = fb;
        }

        double curr_lap_time = (curr_ms > 0 && curr_ms < 600000) ? (curr_ms / 1000.0) : 0.0;
        double last_lap_time = (last_ms > 0 && last_ms < 600000) ? (last_ms / 1000.0) : 0.0;
        double best_lap_time = (best_ms > 0 && best_ms < 600000) ? (best_ms / 1000.0) : 0.0;

        int32_t s1_ms = (!curr_splits.empty() && curr_splits.at(0) > 0) ? curr_splits.at(0) : (!last_splits.empty() ? last_splits.at(0) : 0);
        int32_t s2_ms = (curr_splits.size() >= 2 && curr_splits.at(1) > 0) ? curr_splits.at(1) : (last_splits.size() >= 2 ? last_splits.at(1) : 0);

        double s3_s = 0.0;
        if (last_splits.size() >= 3 && last_splits.at(2) > 0) {
            s3_s = std::round(last_splits.at(2)) / 1000.0;
        } else if (last_lap_time > 0.0 && last_splits.size() >= 2 && last_splits.at(0) > 0 && last_splits.at(1) > 0) {
            double diff_s3 = last_lap_time - ((last_splits.at(0) + last_splits.at(1)) / 1000.0);
            if (diff_s3 > 1.0 && diff_s3 < 300.0) s3_s = std::round(diff_s3 * 1000.0) / 1000.0;
        }
        if (s3_s > 0.0) last_s3_ = s3_s;

        int idle_rpm = static_cast<int>(max_rpm * 0.40);
        int led_pct = 0;
        uint16_t led_bits = 0;
        bool in_fuorigiri = false;

        if (!in_pausa && max_rpm > idle_rpm) {
            double ratio_rpm = (rpm - idle_rpm) / static_cast<double>(max_rpm - idle_rpm);
            led_pct = std::clamp(static_cast<int>((ratio_rpm / 0.88) * 100.0), 0, 100);
            in_fuorigiri = (led_pct >= 100);
            if (in_fuorigiri) {
                bool lampeggio = (static_cast<int>(tempo * 18.0) % 2 == 0);
                led_bits = lampeggio ? 0x7FFF : 0;
                led_pct = lampeggio ? 100 : 0;
            } else {
                int num_leds = static_cast<int>(std::round((led_pct / 100.0) * 15.0));
                led_bits = (num_leds > 0) ? static_cast<uint16_t>((1 << num_leds) - 1) : 0;
            }
        }

        if (last_fuel_lap_ != current_lap) {
            if (last_fuel_lap_ > 0 && start_fuel_ > 0.0 && fuel_l > 0.0) {
                double used = start_fuel_ - fuel_l;
                if (used > 0.05 && used < 25.0) {
                    fuel_history_.push_back(used);
                    if (fuel_history_.size() > 3) fuel_history_.erase(fuel_history_.begin());
                }
            }
            last_fuel_lap_ = current_lap;
            if (fuel_l > 0.0) start_fuel_ = fuel_l;
        } else if (start_fuel_ > 0.0 && fuel_l > start_fuel_ + 0.5) {
            start_fuel_ = fuel_l;
        }

        double avg_fuel = fuel_history_.empty()
                              ? 2.5
                              : (std::accumulate(fuel_history_.begin(), fuel_history_.end(), 0.0) / static_cast<double>(fuel_history_.size()));
        double fuel_laps = (fuel_l > 0.0 && avg_fuel > 0.05) ? std::round((fuel_l / avg_fuel) * 10.0) / 10.0 : 0.0;

        DashState snapshot;
        {
            std::lock_guard<std::mutex> lk(dash_mtx);
            dash_state.sim = "Assetto Corsa Competizione";
            dash_state.gear = gear_str;
            dash_state.speed = speed_kmh;
            dash_state.rpm = rpm;
            dash_state.max_rpm = max_rpm;
            dash_state.led_pct = led_pct;
            dash_state.fuel = fuel_l;
            dash_state.fuel_laps = fuel_laps;
            dash_state.cur_lap = curr_lap_time;
            dash_state.last_lap = last_lap_time;
            dash_state.best_lap = best_lap_time;
            dash_state.lap_progress = lap_progress;
            dash_state.lap_dist = lap_progress * track_len_;
            dash_state.lap_valid = true;
            dash_state.lap = current_lap;
            dash_state.pos = std::max(1, static_cast<int>(pos));
            dash_state.s1 = s1_ms / 1000.0;
            dash_state.s2 = s2_ms / 1000.0;
            dash_state.s3 = last_s3_;
            dash_state.tyre_fl = t_fl;
            dash_state.tyre_fr = t_fr;
            dash_state.tyre_rl = t_rl;
            dash_state.tyre_rr = t_rr;
            dash_state.has_imo = has_real_imo;
            if (has_real_imo) {
                dash_state.tyre_fl_imo = shm_imo_.at(0);
                dash_state.tyre_fr_imo = shm_imo_.at(1);
                dash_state.tyre_rl_imo = shm_imo_.at(2);
                dash_state.tyre_rr_imo = shm_imo_.at(3);
            } else {
                dash_state.tyre_fl_imo = {static_cast<double>(t_fl), static_cast<double>(t_fl), static_cast<double>(t_fl)};
                dash_state.tyre_fr_imo = {static_cast<double>(t_fr), static_cast<double>(t_fr), static_cast<double>(t_fr)};
                dash_state.tyre_rl_imo = {static_cast<double>(t_rl), static_cast<double>(t_rl), static_cast<double>(t_rl)};
                dash_state.tyre_rr_imo = {static_cast<double>(t_rr), static_cast<double>(t_rr), static_cast<double>(t_rr)};
            }
            dash_state.tyre_press = shm_press_;
            dash_state.tyre_wear = {static_cast<double>(shm_wear_.at(0)), static_cast<double>(shm_wear_.at(1)),
                                    static_cast<double>(shm_wear_.at(2)), static_cast<double>(shm_wear_.at(3))};
            dash_state.tc = shm_tc_;
            dash_state.abs = shm_abs_;
            dash_state.bias = shm_bb_;
            dash_state.brake_bias = shm_bb_;
            dash_state.ers = -1.0;
            dash_state.ers_active = 0;
            dash_state.ers_charging = 0;
            dash_state.ers_mode = 0;
            dash_state.flag = shm_flag_;
            dash_state.engine_temp = shm_engine_temp_;
                dash_state.brake_fl = shm_brakes_.at(0);
                dash_state.brake_fr = shm_brakes_.at(1);
                dash_state.brake_rl = shm_brakes_.at(2);
                dash_state.brake_rr = shm_brakes_.at(3);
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

        frame_id_ = (frame_id_ + 1) & 0xFFFFFFFF;
        std::vector<std::vector<uint8_t>> pkts;

        f1udp::PacketCarTelemetryData p6{};
        p6.m_header.m_packetId = 6;
        p6.m_header.m_sessionTime = session_time;
        p6.m_header.m_frameIdentifier = frame_id_;
        p6.m_carTelemetryData.m_speed = static_cast<uint16_t>(speed_kmh);
        p6.m_carTelemetryData.m_throttle = 1.0f;
        p6.m_carTelemetryData.m_gear = static_cast<int8_t>(gear_display);
        p6.m_carTelemetryData.m_engineRPM = static_cast<uint16_t>(rpm);
        p6.m_carTelemetryData.m_revLightsPercent = static_cast<uint8_t>(led_pct);
        p6.m_carTelemetryData.m_revLightsBitValue = led_bits;
        p6.m_carTelemetryData.m_tyresSurfaceTemperature = {static_cast<uint8_t>(t_rl), static_cast<uint8_t>(t_rr), static_cast<uint8_t>(t_fl), static_cast<uint8_t>(t_fr)};
        p6.m_carTelemetryData.m_tyresInnerTemperature = {static_cast<uint8_t>(t_rl), static_cast<uint8_t>(t_rr), static_cast<uint8_t>(t_fl), static_cast<uint8_t>(t_fr)};
        p6.m_carTelemetryData.m_engineTemperature = static_cast<uint16_t>(std::clamp(shm_engine_temp_, 0, 250));
        pkts.push_back(f1udp::to_bytes(p6));

        if (tempo - last_slow_ts_ >= 0.2) {
            last_slow_ts_ = tempo;

            f1udp::PacketSessionData p1{};
            p1.m_header.m_packetId = 1;
            p1.m_header.m_sessionTime = session_time;
            p1.m_header.m_frameIdentifier = frame_id_;
            p1.m_trackTemperature = static_cast<int8_t>(track_temp_);
            p1.m_airTemperature = static_cast<int8_t>(air_temp_);
            p1.m_trackLength = static_cast<uint16_t>(track_len_);
            p1.m_sessionType = 10;
            p1.m_formula = 1;

            uint8_t settore = (lap_progress < 0.333) ? 0 : ((lap_progress < 0.666) ? 1 : 2);
            float distanza_giro = static_cast<float>(lap_progress * track_len_);
            float distanza_tot = static_cast<float>(((current_lap - 1) + lap_progress) * track_len_);

            f1udp::PacketLapData p2{};
            p2.m_header.m_packetId = 2;
            p2.m_header.m_sessionTime = session_time;
            p2.m_header.m_frameIdentifier = frame_id_;
            float ll_f = static_cast<float>(last_lap_time);
            float cl_f = static_cast<float>(curr_lap_time);
            uint16_t s1_u = static_cast<uint16_t>(std::clamp(s1_ms, 0, 65535));
            uint16_t s2_u = static_cast<uint16_t>(std::clamp(s2_ms, 0, 65535));
            float bl_f = static_cast<float>(best_lap_time);
            std::memcpy(p2.m_payload.data() + 0, &ll_f, 4);
            std::memcpy(p2.m_payload.data() + 4, &cl_f, 4);
            std::memcpy(p2.m_payload.data() + 8, &s1_u, 2);
            std::memcpy(p2.m_payload.data() + 10, &s2_u, 2);
            std::memcpy(p2.m_payload.data() + 12, &bl_f, 4);
            std::memcpy(p2.m_payload.data() + 24, &distanza_giro, 4);
            std::memcpy(p2.m_payload.data() + 28, &distanza_tot, 4);
            p2.m_payload.at(34) = static_cast<uint8_t>(std::max(1, static_cast<int>(pos)));
            p2.m_payload.at(35) = static_cast<uint8_t>(current_lap);
            p2.m_payload.at(36) = 0;
            p2.m_payload.at(37) = settore;
            p2.m_payload.at(41) = 0;
            p2.m_payload.at(42) = 0;
            p2.m_payload.at(43) = 2;

            f1udp::PacketCarStatusData p7{};
            p7.m_header.m_packetId = 7;
            p7.m_header.m_sessionTime = session_time;
            p7.m_header.m_frameIdentifier = frame_id_;
            p7.m_carStatusData.m_tractionControl = (shm_tc_ <= 0) ? 0 : (shm_tc_ <= 4 ? 1 : 2);
            p7.m_carStatusData.m_antiLockBrakes = (shm_abs_ > 0) ? 1 : 0;
            p7.m_carStatusData.m_fuelMix = 1;
            p7.m_carStatusData.m_frontBrakeBias = static_cast<uint8_t>((shm_bb_ > 0.0) ? std::clamp(static_cast<int>(std::round(shm_bb_)), 20, 90) : 50);
            p7.m_carStatusData.m_fuelInTank = static_cast<float>(fuel_l);
            p7.m_carStatusData.m_fuelCapacity = 100.0f;
            p7.m_carStatusData.m_fuelRemainingLaps = static_cast<float>(fuel_laps);
            p7.m_carStatusData.m_maxRPM = static_cast<uint16_t>((max_rpm > 2000) ? static_cast<int>(max_rpm * 0.88) : 7500);
            p7.m_carStatusData.m_idleRPM = static_cast<uint16_t>(idle_rpm);
            p7.m_carStatusData.m_maxGears = 8;

            uint8_t w_fl = static_cast<uint8_t>(std::clamp(100 - shm_wear_.at(0), 0, 100));
            uint8_t w_fr = static_cast<uint8_t>(std::clamp(100 - shm_wear_.at(1), 0, 100));
            uint8_t w_rl = static_cast<uint8_t>(std::clamp(100 - shm_wear_.at(2), 0, 100));
            uint8_t w_rr = static_cast<uint8_t>(std::clamp(100 - shm_wear_.at(3), 0, 100));
            p7.m_carStatusData.m_tyresWear = {w_rl, w_rr, w_fl, w_fr};

            int8_t fia_flag = 0;
            if (in_fuorigiri) {
                fia_flag = (static_cast<int>(tempo * 20.0) % 2 == 0) ? 2 : 4;
            } else if (shm_flag_ == "green") fia_flag = 1;
            else if (shm_flag_ == "blue") fia_flag = 2;
            else if (shm_flag_ == "yellow") fia_flag = 3;
            else if (shm_flag_ == "white") fia_flag = 4;
            p7.m_carStatusData.m_vehicleFiaFlags = fia_flag;

            pkts.push_back(f1udp::to_bytes(p1));
            pkts.push_back(f1udp::to_bytes(p2));
            pkts.push_back(f1udp::to_bytes(p7));
        }

        router.send_frame(out_sock, ip_display, porta_display, snapshot, pkts);
    }
}

} // namespace osw
