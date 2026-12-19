#include "osw/rrre_bridge.hpp"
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

    RrreBridge::RrreBridge() : start_mono_(std::chrono::steady_clock::now()) {}

    void RrreBridge::process_packet(const uint8_t* data, size_t len,
                                    const UdpSocket& out_sock,
                                    const std::string& ip_display,
                                    uint16_t porta_display,
                                    DashState& dash_state,
                                    std::mutex& dash_mtx,
                                    MultiProtocolRouter& router) {
        constexpr size_t BASE_SIZE = sizeof(R3eBasePacket);
        if (!data || len < BASE_SIZE) return;

        R3eBasePacket base{};
        std::memcpy(&base, data, BASE_SIZE);
        if (std::memcmp(base.magic.data(), "R3EM", 4) != 0) return;

        double p_fl = 0.0, p_fr = 0.0, p_rl = 0.0, p_rr = 0.0;
        int life_fl = 100, life_fr = 100, life_rl = 100, life_rr = 100;

        if (len >= BASE_SIZE + 32) {
            float pf1 = read_unaligned<float>(data, BASE_SIZE + 0);
            float pf2 = read_unaligned<float>(data, BASE_SIZE + 4);
            float pf3 = read_unaligned<float>(data, BASE_SIZE + 8);
            float pf4 = read_unaligned<float>(data, BASE_SIZE + 12);
            float wf1 = read_unaligned<float>(data, BASE_SIZE + 16);
            float wf2 = read_unaligned<float>(data, BASE_SIZE + 20);
            float wf3 = read_unaligned<float>(data, BASE_SIZE + 24);
            float wf4 = read_unaligned<float>(data, BASE_SIZE + 28);

            p_fl = (pf1 >= 50.0f && pf1 <= 450.0f) ? std::round(pf1 * 0.1450377 * 10.0) / 10.0 : 0.0;
            p_fr = (pf2 >= 50.0f && pf2 <= 450.0f) ? std::round(pf2 * 0.1450377 * 10.0) / 10.0 : 0.0;
            p_rl = (pf3 >= 50.0f && pf3 <= 450.0f) ? std::round(pf3 * 0.1450377 * 10.0) / 10.0 : 0.0;
            p_rr = (pf4 >= 50.0f && pf4 <= 450.0f) ? std::round(pf4 * 0.1450377 * 10.0) / 10.0 : 0.0;

            life_fl = (wf1 >= 0.0f && wf1 <= 1.0f) ? std::clamp(static_cast<int>(std::round(wf1 * 100.0f)), 0, 100) : 100;
            life_fr = (wf2 >= 0.0f && wf2 <= 1.0f) ? std::clamp(static_cast<int>(std::round(wf2 * 100.0f)), 0, 100) : 100;
            life_rl = (wf3 >= 0.0f && wf3 <= 1.0f) ? std::clamp(static_cast<int>(std::round(wf3 * 100.0f)), 0, 100) : 100;
            life_rr = (wf4 >= 0.0f && wf4 <= 1.0f) ? std::clamp(static_cast<int>(std::round(wf4 * 100.0f)), 0, 100) : 100;
        }

        int tc_v = 0, abs_v = 0;
        double bb_v = 0.0;
        std::string flag_str = "none";

        if (len >= BASE_SIZE + 48) {
            tc_v = read_unaligned<int32_t>(data, BASE_SIZE + 32);
            abs_v = read_unaligned<int32_t>(data, BASE_SIZE + 36);
            float bb_rear = read_unaligned<float>(data, BASE_SIZE + 40);
            int32_t flag_id = read_unaligned<int32_t>(data, BASE_SIZE + 44);
            if (bb_rear >= 0.05f && bb_rear <= 0.95f) {
                bb_v = std::round((1.0 - bb_rear) * 1000.0) / 10.0;
            }
            if (flag_id == 1) flag_str = "blue";
            else if (flag_id == 2) flag_str = "yellow";
        }

        double tempo = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
        float session_time = std::chrono::duration<float>(std::chrono::steady_clock::now() - start_mono_).count();

        int rpm = std::clamp(base.rpm, 0, 20000);
        int max_rpm = (base.max_rpm > 1000) ? std::clamp(base.max_rpm, 4000, 20000) : 8500;
        int speed_kmh = std::clamp(static_cast<int>(std::round(base.speed_f)), 0, 380);

        int gear_display = 0;
        std::string gear_str = "N";
        if (base.gear_raw < 0) {
            gear_display = -1;
            gear_str = "R";
        } else if (base.gear_raw == 0) {
            gear_display = 0;
            gear_str = "N";
        } else {
            gear_display = std::clamp(base.gear_raw, 1, 8);
            gear_str = std::to_string(gear_display);
        }

        bool in_pausa = (rpm == 0);
        int idle_rpm = 1200;
        int led_pct = 0;
        uint16_t led_bits = 0;
        bool in_fuorigiri = false;

        if (!in_pausa && max_rpm > idle_rpm) {
            double ratio_rpm = (rpm - idle_rpm) / static_cast<double>(max_rpm - idle_rpm);
            led_pct = std::clamp(static_cast<int>((ratio_rpm / 0.93) * 100.0), 0, 100);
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
        double fuel_in_tank = std::clamp(static_cast<double>(base.fuel_l), 0.0, 200.0);
        double fuel_cap = std::max({fuel_in_tank, static_cast<double>(base.max_fuel_l), 1.0});
        int lap_now = std::max(1, base.current_lap);

        if (last_fuel_lap_ != lap_now) {
            if (last_fuel_lap_ > 0 && start_fuel_ > 0.0 && fuel_in_tank > 0.0) {
                double used = start_fuel_ - fuel_in_tank;
                if (used > 0.05 && used < 25.0) {
                    fuel_history_.push_back(used);
                    if (fuel_history_.size() > 3) fuel_history_.erase(fuel_history_.begin());
                }
            }
            last_fuel_lap_ = lap_now;
            if (fuel_in_tank > 0.0) start_fuel_ = fuel_in_tank;
        } else if (start_fuel_ > 0.0 && fuel_in_tank > start_fuel_ + 0.5) {
            start_fuel_ = fuel_in_tank;
        }

        double avg_fuel = fuel_history_.empty()
        ? 2.2
        : (std::accumulate(fuel_history_.begin(), fuel_history_.end(), 0.0) / static_cast<double>(fuel_history_.size()));
        double fuel_laps = (fuel_in_tank > 0.0 && avg_fuel > 0.05) ? std::round((fuel_in_tank / avg_fuel) * 10.0) / 10.0 : 0.0;

        int air_temp_c = std::clamp(static_cast<int>(std::round(base.air_t)), -10, 60);
        int track_temp_c = std::clamp(static_cast<int>(std::round(base.track_t)), -10, 80);
        double fallback_temp = std::clamp(static_cast<double>(track_temp_c > 0 ? track_temp_c : 25), 15.0, 45.0);

        int temp_fl = ema_main_.filter(0, base.t_fl, fallback_temp);
        int temp_fr = ema_main_.filter(1, base.t_fr, fallback_temp);
        int temp_rl = ema_main_.filter(2, base.t_rl, fallback_temp);
        int temp_rr = ema_main_.filter(3, base.t_rr, fallback_temp);

        bool has_real_imo = false;
        std::array<double, 3> imo_fl{static_cast<double>(temp_fl), static_cast<double>(temp_fl), static_cast<double>(temp_fl)};
        std::array<double, 3> imo_fr{static_cast<double>(temp_fr), static_cast<double>(temp_fr), static_cast<double>(temp_fr)};
        std::array<double, 3> imo_rl{static_cast<double>(temp_rl), static_cast<double>(temp_rl), static_cast<double>(temp_rl)};
        std::array<double, 3> imo_rr{static_cast<double>(temp_rr), static_cast<double>(temp_rr), static_cast<double>(temp_rr)};

        if (len >= BASE_SIZE + 96) {
            std::array<float, 12> imo_raw{};
            bool any_valid = false;
            for (size_t i = 0; i < 12; ++i) {
                imo_raw.at(i) = read_unaligned<float>(data, BASE_SIZE + 48 + i * 4);
                if (imo_raw.at(i) > 0.5f && imo_raw.at(i) < 180.0f) any_valid = true;
            }
            if (any_valid) {
                has_real_imo = true;
                imo_fl = {static_cast<double>(ema_inner_.filter(0, imo_raw.at(0), temp_fl)),
                    static_cast<double>(ema_mid_.filter(0, imo_raw.at(1), temp_fl)),
                    static_cast<double>(ema_outer_.filter(0, imo_raw.at(2), temp_fl))};
                    imo_fr = {static_cast<double>(ema_inner_.filter(1, imo_raw.at(3), temp_fr)),
                        static_cast<double>(ema_mid_.filter(1, imo_raw.at(4), temp_fr)),
                        static_cast<double>(ema_outer_.filter(1, imo_raw.at(5), temp_fr))};
                        imo_rl = {static_cast<double>(ema_inner_.filter(2, imo_raw.at(6), temp_rl)),
                            static_cast<double>(ema_mid_.filter(2, imo_raw.at(7), temp_rl)),
                            static_cast<double>(ema_outer_.filter(2, imo_raw.at(8), temp_rl))};
                            imo_rr = {static_cast<double>(ema_inner_.filter(3, imo_raw.at(9), temp_rr)),
                                static_cast<double>(ema_mid_.filter(3, imo_raw.at(10), temp_rr)),
                                static_cast<double>(ema_outer_.filter(3, imo_raw.at(11), temp_rr))};
            }
        }

        double curr_lap_s = std::max(0.0, static_cast<double>(base.curr_lap_s));
        double last_lap_s = std::max(0.0, static_cast<double>(base.last_lap_s));
        double best_lap_s = std::max(0.0, static_cast<double>(base.best_lap_s));
        double s1_clean = std::max(0.0, static_cast<double>(base.s1_s));
        double s2_clean = std::max(0.0, static_cast<double>(base.s2_s));

        if (s1_clean > 0.0) seen_s1_ = s1_clean;
        if (s2_clean > 0.0) seen_s2_ = s2_clean;
        if (last_lap_s > 0.0 && seen_s1_ > 0.0 && seen_s2_ > 0.0) {
            double diff_s3 = last_lap_s - (seen_s1_ + seen_s2_);
            if (diff_s3 > 1.0 && diff_s3 < 300.0) last_s3_ = std::round(diff_s3 * 1000.0) / 1000.0;
        }

        int eng_t = (rpm > 1200) ? 92 : std::max(20, track_temp_c);
        int lap_num = std::max(1, base.current_lap);
        int pos_num = std::max(1, base.pos);

        DashState snapshot;
        {
            std::lock_guard<std::mutex> lk(dash_mtx);
            dash_state.sim = "RaceRoom Racing Experience";
            dash_state.gear = gear_str;
            dash_state.speed = speed_kmh;
            dash_state.rpm = rpm;
            dash_state.max_rpm = max_rpm;
            dash_state.led_pct = led_pct;
            dash_state.fuel = fuel_in_tank;
            dash_state.fuel_laps = fuel_laps;
            dash_state.cur_lap = curr_lap_s;
            dash_state.last_lap = last_lap_s;
            dash_state.best_lap = best_lap_s;
        dash_state.lap_progress = std::clamp(static_cast<double>(base.lap_progress), 0.0, 1.0);
        dash_state.lap_dist = dash_state.lap_progress * 5000.0;
        dash_state.lap_valid = true;
            dash_state.lap = lap_num;
            dash_state.pos = pos_num;
            dash_state.s1 = s1_clean;
            dash_state.s2 = s2_clean;
            dash_state.s3 = last_s3_;
            dash_state.tyre_fl = temp_fl;
            dash_state.tyre_fr = temp_fr;
            dash_state.tyre_rl = temp_rl;
            dash_state.tyre_rr = temp_rr;
            dash_state.has_imo = has_real_imo;
            dash_state.tyre_fl_imo = imo_fl;
            dash_state.tyre_fr_imo = imo_fr;
            dash_state.tyre_rl_imo = imo_rl;
            dash_state.tyre_rr_imo = imo_rr;
            dash_state.tyre_press = {p_fl, p_fr, p_rl, p_rr};
            dash_state.tyre_wear = {static_cast<double>(life_fl), static_cast<double>(life_fr),
                static_cast<double>(life_rl), static_cast<double>(life_rr)};
                dash_state.tc = (tc_v >= 0 && tc_v <= 15) ? tc_v : 0;
                dash_state.abs = (abs_v >= 0 && abs_v <= 15) ? abs_v : 0;
                dash_state.bias = bb_v;
                dash_state.brake_bias = bb_v;
                dash_state.flag = flag_str;
                dash_state.engine_temp = eng_t;
                dash_state.ers = -1.0;
                dash_state.ers_active = 0;
                dash_state.ers_charging = 0;
                dash_state.ers_mode = 0;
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
        uint16_t track_len_m = 5000;
        uint8_t settore = (base.lap_progress < 0.333f) ? 0 : ((base.lap_progress < 0.666f) ? 1 : 2);
        float cl_prog = std::clamp(base.lap_progress, 0.0f, 1.0f);
        float distanza_giro = cl_prog * track_len_m;
        float distanza_tot = (static_cast<float>(lap_num - 1) + cl_prog) * track_len_m;

        frame_id_ = (frame_id_ + 1) & 0xFFFFFFFF;
        std::vector<std::vector<uint8_t>> pkts;

        f1udp::PacketMotionData p0{};
        p0.m_header.m_packetId = 0;
        p0.m_header.m_sessionTime = session_time;
        p0.m_header.m_frameIdentifier = frame_id_;

        f1udp::PacketSessionData p1{};
        p1.m_header.m_packetId = 1;
        p1.m_header.m_sessionTime = session_time;
        p1.m_header.m_frameIdentifier = frame_id_;
        p1.m_trackTemperature = static_cast<int8_t>(track_temp_c);
        p1.m_airTemperature = static_cast<int8_t>(air_temp_c);
        p1.m_trackLength = track_len_m;
        p1.m_sessionType = 10;
        p1.m_formula = 0;

        f1udp::PacketLapData p2{};
        p2.m_header.m_packetId = 2;
        p2.m_header.m_sessionTime = session_time;
        p2.m_header.m_frameIdentifier = frame_id_;
        float ll_f = static_cast<float>(last_lap_s);
        float cl_f = static_cast<float>(curr_lap_s);
        uint16_t s1_u = static_cast<uint16_t>(std::clamp(static_cast<int>(s1_clean * 1000.0), 0, 65535));
        uint16_t s2_u = static_cast<uint16_t>(std::clamp(static_cast<int>(s2_clean * 1000.0), 0, 65535));
        float bl_f = static_cast<float>(best_lap_s);
        std::memcpy(p2.m_payload.data() + 0, &ll_f, 4);
        std::memcpy(p2.m_payload.data() + 4, &cl_f, 4);
        std::memcpy(p2.m_payload.data() + 8, &s1_u, 2);
        std::memcpy(p2.m_payload.data() + 10, &s2_u, 2);
        std::memcpy(p2.m_payload.data() + 12, &bl_f, 4);
        std::memcpy(p2.m_payload.data() + 24, &distanza_giro, 4);
        std::memcpy(p2.m_payload.data() + 28, &distanza_tot, 4);
        p2.m_payload.at(34) = static_cast<uint8_t>(pos_num);
        p2.m_payload.at(35) = static_cast<uint8_t>(lap_num);
        p2.m_payload.at(36) = 0;
        p2.m_payload.at(37) = settore;
        p2.m_payload.at(41) = 0;
        p2.m_payload.at(42) = 0;
        p2.m_payload.at(43) = 2;
        p2.m_payload.at(44) = 4;
        p2.m_payload.at(45) = 2;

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
        p6.m_carTelemetryData.m_tyresSurfaceTemperature = {static_cast<uint8_t>(temp_rl), static_cast<uint8_t>(temp_rr), static_cast<uint8_t>(temp_fl), static_cast<uint8_t>(temp_fr)};
        p6.m_carTelemetryData.m_tyresInnerTemperature = {static_cast<uint8_t>(temp_rl), static_cast<uint8_t>(temp_rr), static_cast<uint8_t>(temp_fl), static_cast<uint8_t>(temp_fr)};
        p6.m_carTelemetryData.m_engineTemperature = static_cast<uint16_t>(eng_t);

        f1udp::PacketCarStatusData p7{};
        p7.m_header.m_packetId = 7;
        p7.m_header.m_sessionTime = session_time;
        p7.m_header.m_frameIdentifier = frame_id_;
        p7.m_carStatusData.m_tractionControl = (tc_v <= 0) ? 0 : (tc_v <= 3 ? 1 : 2);
        p7.m_carStatusData.m_antiLockBrakes = (abs_v > 0) ? 1 : 0;
        p7.m_carStatusData.m_fuelMix = 1;
        p7.m_carStatusData.m_frontBrakeBias = static_cast<uint8_t>((bb_v > 0.0) ? std::clamp(static_cast<int>(std::round(bb_v)), 20, 90) : 50);
        p7.m_carStatusData.m_fuelInTank = static_cast<float>(fuel_in_tank);
        p7.m_carStatusData.m_fuelCapacity = static_cast<float>(fuel_cap);
        p7.m_carStatusData.m_fuelRemainingLaps = static_cast<float>(fuel_laps);
        p7.m_carStatusData.m_maxRPM = static_cast<uint16_t>((max_rpm > 2000) ? static_cast<int>(max_rpm * 0.93) : 7500);
        p7.m_carStatusData.m_idleRPM = static_cast<uint16_t>(idle_rpm);
        p7.m_carStatusData.m_maxGears = 8;
        p7.m_carStatusData.m_tyresWear = {
            static_cast<uint8_t>(std::max(0, 100 - life_rl)),
            static_cast<uint8_t>(std::max(0, 100 - life_rr)),
            static_cast<uint8_t>(std::max(0, 100 - life_fl)),
            static_cast<uint8_t>(std::max(0, 100 - life_fr))
        };

        int8_t fia_flag = 0;
        if (in_fuorigiri) {
            fia_flag = (static_cast<int>(tempo * 20.0) % 2 == 0) ? 2 : 4;
        } else if (flag_str == "green") fia_flag = 1;
        else if (flag_str == "blue") fia_flag = 2;
        else if (flag_str == "yellow") fia_flag = 3;
        else if (flag_str == "white") fia_flag = 4;
        p7.m_carStatusData.m_vehicleFiaFlags = fia_flag;

        pkts.push_back(f1udp::to_bytes(p0));
        pkts.push_back(f1udp::to_bytes(p1));
        pkts.push_back(f1udp::to_bytes(p2));
        pkts.push_back(f1udp::to_bytes(p6));
        pkts.push_back(f1udp::to_bytes(p7));

        router.send_frame(out_sock, ip_display, porta_display, snapshot, pkts);
                                    }

} // namespace osw
