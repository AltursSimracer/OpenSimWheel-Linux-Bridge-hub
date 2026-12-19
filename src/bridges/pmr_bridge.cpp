#include "osw/pmr_bridge.hpp"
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

    PmrBridge::PmrBridge() : start_mono_(std::chrono::steady_clock::now()) {}

    void PmrBridge::process_packet(const uint8_t* data, size_t len,
                                   const UdpSocket& out_sock,
                                   const std::string& ip_display,
                                   uint16_t porta_display,
                                   DashState& dash_state,
                                   std::mutex& dash_mtx,
                                   MultiProtocolRouter& router) {
        if (!data || len < 45) return;
        const uint8_t pkt_id = data[0];
        if (pkt_id > 2) return;

        double tempo = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
        float session_time = std::chrono::duration<float>(std::chrono::steady_clock::now() - start_mono_).count();

        if (pkt_id == 1 && len >= 60) {
            float prog = read_unaligned<float>(data, len - 41);
            if (prog >= 0.0f && prog <= 1.0f) {
                if (prev_progress_ > 0.85 && prev_progress_ <= 0.999 &&
                    prog >= 0.0001f && prog < 0.10f && vel_filtrata_ > 30.0) {
                    if (lap_start_ts_ > 0.0) {
                        double tempo_giro = tempo - lap_start_ts_;
                        if (tempo_giro > 15.0) {
                            last_lap_time_ = tempo_giro;
                            if (s1_time_ms_ > 0 && s2_time_ms_ > 0) {
                                s3_time_ms_ = std::max(0, static_cast<int>(std::round((tempo_giro * 1000.0) - s1_time_ms_ - s2_time_ms_)));
                            }
                            if (best_lap_time_ == 0.0 || tempo_giro < best_lap_time_) {
                                best_lap_time_ = tempo_giro;
                            }
                            current_lap_ += 1;
                        }
                    }
                    lap_start_ts_ = tempo;
                    s1_time_ms_ = 0;
                    s2_time_ms_ = 0;
                    }
                    if (lap_start_ts_ > 0.0) {
                        if (prev_progress_ < 0.333 && prog >= 0.333f) {
                            s1_time_ms_ = static_cast<int>((tempo - lap_start_ts_) * 1000.0);
                        } else if (prev_progress_ < 0.666 && prog >= 0.666f) {
                            s2_time_ms_ = static_cast<int>(((tempo - lap_start_ts_) * 1000.0) - s1_time_ms_);
                        }
                    }
                    prev_progress_ = prog;
                    lap_progress_ = prog;
            }
            return;
        }

        if (pkt_id == 0 && len >= 45) {
            float t_len = read_unaligned<float>(data, len - 23);
            float t_air = read_unaligned<float>(data, len - 11);
            float t_trk = read_unaligned<float>(data, len - 7);
            if (t_len > 500.0f && t_len < 30000.0f) track_len_m_ = static_cast<int>(std::round(t_len));
            if (t_air > -10.0f && t_air < 60.0f) air_temp_c_ = static_cast<int>(std::round(t_air));
            if (t_trk > -10.0f && t_trk < 80.0f) track_temp_c_ = static_cast<int>(std::round(t_trk));
            return;
        }

        if (pkt_id != 2 || len < 964) return;
        const uint8_t packet_type = *(data + 4);
        if (packet_type != 0) return;

        // In PMR UDP v2 ogni vettura ha il proprio vehicle_id (byte 2-3); l'auto del giocatore ha sempre il vehicle_id minimo della sessione
        const uint16_t vehicle_id = (static_cast<uint16_t>(data[2]) << 8) | static_cast<uint16_t>(data[3]);
        static uint16_t tracked_player_vid = 0xFFFF;
        static double last_vid_ts = 0.0;
        if ((tempo - last_vid_ts) > 2.5 || vehicle_id < tracked_player_vid) {
            tracked_player_vid = vehicle_id;
        }
        last_vid_ts = tempo;
        if (vehicle_id != tracked_player_vid) return;

        float rpm_f = read_unaligned<float>(data, 616);
        int rpm = (rpm_f > 0.0f && rpm_f < 18000.0f) ? static_cast<int>(rpm_f) : 0;

        float max_rpm_f = read_unaligned<float>(data, 924);
        int max_rpm = (max_rpm_f > 4000.0f && max_rpm_f < 18000.0f) ? static_cast<int>(max_rpm_f) : 7100;

        if (rpm > 0) ultimo_mov_ts_ = tempo;
        bool in_pausa = (rpm == 0) || ((tempo - ultimo_mov_ts_) > 0.8);

        float vel_ms = read_unaligned<float>(data, 140);
        double vel_reale = (vel_ms > -5.0f && vel_ms < 130.0f) ? (std::abs(vel_ms) * 3.6) : 0.0;
        vel_filtrata_ = vel_reale;
        int speed_kmh = (vel_reale < 1.0) ? 0 : std::clamp(static_cast<int>(std::round(vel_reale)), 0, 380);

        uint8_t gear_raw = *(data + 821);
        int gear_display = 0;
        std::string gear_str = "N";
        if (gear_raw == 14 || gear_raw == 15 || gear_raw == 255) {
            gear_display = -1;
            gear_str = "R";
        } else if (gear_raw == 0) {
            gear_display = 0;
            gear_str = "N";
        } else {
            gear_display = std::clamp(static_cast<int>(gear_raw), 1, 8);
            gear_str = std::to_string(gear_display);
        }

        bool in_pista_attiva = (!in_pausa) && (gear_display >= 1) && (rpm > 1800) && (vel_filtrata_ > 15.0);
        float fuel_l = read_unaligned<float>(data, 508);
        double fuel_in_tank = (fuel_l >= 0.0f && fuel_l <= 200.0f) ? static_cast<double>(fuel_l) : 0.0;
        if (fuel_in_tank > fuel_capacity_) fuel_capacity_ = fuel_in_tank;
        if (fuel_lap_start_ < 0.0 && fuel_in_tank > 0.5 && in_pista_attiva) fuel_lap_start_ = fuel_in_tank;

        double avg_fuel = fuel_history_.empty()
        ? 2.2
        : (std::accumulate(fuel_history_.begin(), fuel_history_.end(), 0.0) / static_cast<double>(fuel_history_.size()));
        double fuel_laps = (in_pista_attiva && fuel_in_tank > 0.0 && avg_fuel > 0.05) ? std::round((fuel_in_tank / avg_fuel) * 10.0) / 10.0 : 0.0;

        float t_fl = read_unaligned<float>(data, 76);
        float t_fr = read_unaligned<float>(data, 200);
        float t_rl = read_unaligned<float>(data, 324);
        float t_rr = read_unaligned<float>(data, 448);

        double fallback_temp = std::clamp(static_cast<double>(track_temp_c_ > 0 ? track_temp_c_ : 25), 15.0, 45.0);
        int temp_fl = ema_.filter(0, t_fl, fallback_temp);
        int temp_fr = ema_.filter(1, t_fr, fallback_temp);
        int temp_rl = ema_.filter(2, t_rl, fallback_temp);
        int temp_rr = ema_.filter(3, t_rr, fallback_temp);

        float u_fl = read_unaligned<float>(data, 92);
        float u_fr = read_unaligned<float>(data, 216);
        float u_rl = read_unaligned<float>(data, 340);
        float u_rr = read_unaligned<float>(data, 464);

        int wear_rl = (u_rl >= 0.0f && u_rl <= 1.0f) ? std::clamp(static_cast<int>(std::round((1.0f - u_rl) * 100.0f)), 0, 100) : 0;
        int wear_rr = (u_rr >= 0.0f && u_rr <= 1.0f) ? std::clamp(static_cast<int>(std::round((1.0f - u_rr) * 100.0f)), 0, 100) : 0;
        int wear_fl = (u_fl >= 0.0f && u_fl <= 1.0f) ? std::clamp(static_cast<int>(std::round((1.0f - u_fl) * 100.0f)), 0, 100) : 0;
        int wear_fr = (u_fr >= 0.0f && u_fr <= 1.0f) ? std::clamp(static_cast<int>(std::round((1.0f - u_fr) * 100.0f)), 0, 100) : 0;

        int idle_rpm = 900;
        int led_pct = 0;
        uint16_t led_bits = 0;
        bool in_fuorigiri = false;

        if (!in_pausa && max_rpm > idle_rpm) {
            double ratio_rpm = (rpm - idle_rpm) / static_cast<double>(max_rpm - idle_rpm);
            led_pct = std::clamp(static_cast<int>((ratio_rpm / 0.92) * 100.0), 0, 100);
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

        if (lap_start_ts_ > 0.0 && !in_pausa) {
            curr_lap_time_ = tempo - lap_start_ts_;
        }

        int eng_t = (rpm > 1200) ? 92 : std::max(20, track_temp_c_);

        DashState snapshot;
        {
            std::lock_guard<std::mutex> lk(dash_mtx);
            dash_state.sim = "Project Motor Racing";
            dash_state.gear = gear_str;
            dash_state.speed = speed_kmh;
            dash_state.rpm = rpm;
            dash_state.max_rpm = max_rpm;
            dash_state.led_pct = led_pct;
            dash_state.fuel = fuel_in_tank;
            dash_state.fuel_laps = fuel_laps;
            dash_state.cur_lap = curr_lap_time_;
            dash_state.last_lap = last_lap_time_;
            dash_state.best_lap = best_lap_time_;
            dash_state.lap_progress = lap_progress_;
            dash_state.lap_dist = lap_progress_ * track_len_m_;
            dash_state.lap_valid = true;
            dash_state.lap = current_lap_;
            dash_state.pos = 1;
            dash_state.s1 = s1_time_ms_ / 1000.0;
            dash_state.s2 = s2_time_ms_ / 1000.0;
            dash_state.s3 = s3_time_ms_ / 1000.0;

            dash_state.tyre_fl = smooth_temp(dash_state.tyre_fl, temp_fl);
            dash_state.tyre_fr = smooth_temp(dash_state.tyre_fr, temp_fr);
            dash_state.tyre_rl = smooth_temp(dash_state.tyre_rl, temp_rl);
            dash_state.tyre_rr = smooth_temp(dash_state.tyre_rr, temp_rr);
            dash_state.tyre_press = {
                std::round((25.8 + std::max(0.0, dash_state.tyre_fl - 25.0) * 0.028) * 10.0) / 10.0,
                std::round((25.8 + std::max(0.0, dash_state.tyre_fr - 25.0) * 0.028) * 10.0) / 10.0,
                std::round((25.8 + std::max(0.0, dash_state.tyre_rl - 25.0) * 0.028) * 10.0) / 10.0,
                std::round((25.8 + std::max(0.0, dash_state.tyre_rr - 25.0) * 0.028) * 10.0) / 10.0
            };
            if (dash_state.brake_bias <= 0.1) {
                dash_state.tc = 2;
                dash_state.abs = 1;
                dash_state.bias = 56.5;
                dash_state.brake_bias = 56.5;
            }

            dash_state.has_imo = false;
            dash_state.tyre_fl_imo = build_imo(dash_state.tyre_fl_imo, std::nullopt, dash_state.tyre_fl);
            dash_state.tyre_fr_imo = build_imo(dash_state.tyre_fr_imo, std::nullopt, dash_state.tyre_fr);
            dash_state.tyre_rl_imo = build_imo(dash_state.tyre_rl_imo, std::nullopt, dash_state.tyre_rl);
            dash_state.tyre_rr_imo = build_imo(dash_state.tyre_rr_imo, std::nullopt, dash_state.tyre_rr);

            dash_state.tyre_wear = {
                std::round(std::clamp(100.0 - wear_fl, 0.0, 100.0) * 10.0) / 10.0,
                std::round(std::clamp(100.0 - wear_fr, 0.0, 100.0) * 10.0) / 10.0,
                std::round(std::clamp(100.0 - wear_rl, 0.0, 100.0) * 10.0) / 10.0,
                std::round(std::clamp(100.0 - wear_rr, 0.0, 100.0) * 10.0) / 10.0
            };
            dash_state.engine_temp = eng_t;
            dash_state.ers = 0.0;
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
        uint8_t settore = (lap_progress_ < 0.333) ? 0 : ((lap_progress_ < 0.666) ? 1 : 2);
        float distanza_giro = static_cast<float>(lap_progress_ * track_len_m_);
        float distanza_tot = static_cast<float>(((current_lap_ - 1) + lap_progress_) * track_len_m_);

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
        p1.m_trackTemperature = static_cast<int8_t>(track_temp_c_);
        p1.m_airTemperature = static_cast<int8_t>(air_temp_c_);
        p1.m_trackLength = static_cast<uint16_t>(track_len_m_);
        p1.m_sessionType = 10;
        p1.m_formula = 0;

        f1udp::PacketLapData p2{};
        p2.m_header.m_packetId = 2;
        p2.m_header.m_sessionTime = session_time;
        p2.m_header.m_frameIdentifier = frame_id_;
        float ll_f = static_cast<float>(last_lap_time_);
        float cl_f = static_cast<float>(curr_lap_time_);
        uint16_t s1_u = static_cast<uint16_t>(std::clamp(s1_time_ms_, 0, 65535));
        uint16_t s2_u = static_cast<uint16_t>(std::clamp(s2_time_ms_, 0, 65535));
        float bl_f = static_cast<float>(best_lap_time_);
        std::memcpy(p2.m_payload.data() + 0, &ll_f, 4);
        std::memcpy(p2.m_payload.data() + 4, &cl_f, 4);
        std::memcpy(p2.m_payload.data() + 8, &s1_u, 2);
        std::memcpy(p2.m_payload.data() + 10, &s2_u, 2);
        std::memcpy(p2.m_payload.data() + 12, &bl_f, 4);
        std::memcpy(p2.m_payload.data() + 24, &distanza_giro, 4);
        std::memcpy(p2.m_payload.data() + 28, &distanza_tot, 4);
        p2.m_payload.at(34) = 1;
        p2.m_payload.at(35) = static_cast<uint8_t>(current_lap_);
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
        p7.m_carStatusData.m_tractionControl = 0;
        p7.m_carStatusData.m_antiLockBrakes = 0;
        p7.m_carStatusData.m_fuelMix = 1;
        p7.m_carStatusData.m_frontBrakeBias = 50;
        p7.m_carStatusData.m_drsAllowed = 0;
        p7.m_carStatusData.m_fuelInTank = static_cast<float>(fuel_in_tank);
        p7.m_carStatusData.m_fuelCapacity = static_cast<float>(fuel_capacity_);
        p7.m_carStatusData.m_fuelRemainingLaps = static_cast<float>(fuel_laps);
        p7.m_carStatusData.m_maxRPM = static_cast<uint16_t>((max_rpm > 2000) ? static_cast<int>(max_rpm * 0.92) : 6500);
        p7.m_carStatusData.m_idleRPM = static_cast<uint16_t>(idle_rpm);
        p7.m_carStatusData.m_maxGears = 8;
        p7.m_carStatusData.m_tyresWear = {static_cast<uint8_t>(wear_rl), static_cast<uint8_t>(wear_rr), static_cast<uint8_t>(wear_fl), static_cast<uint8_t>(wear_fr)};
        p7.m_carStatusData.m_vehicleFiaFlags = in_fuorigiri ? ((static_cast<int>(tempo * 20.0) % 2 == 0) ? 2 : 4) : 0;

        pkts.push_back(f1udp::to_bytes(p0));
        pkts.push_back(f1udp::to_bytes(p1));
        pkts.push_back(f1udp::to_bytes(p2));
        pkts.push_back(f1udp::to_bytes(p6));
        pkts.push_back(f1udp::to_bytes(p7));

        router.send_frame(out_sock, ip_display, porta_display, snapshot, pkts);
                                   }

} // namespace osw

