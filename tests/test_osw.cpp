#include "osw/telemetry_math.hpp"
#include "osw/ini_config.hpp"
#include "osw/udp_socket.hpp"
#include "osw/ac_ace_bridge.hpp"
#include "osw/lmu_bridge.hpp"
#include "osw/rrre_bridge.hpp"
#include "osw/acc_bridge.hpp"
#include "osw/pmr_bridge.hpp"
#include "osw/dash_state.hpp"
#include "osw/output_router.hpp"
#include "osw/wheel_tuner.hpp"
#include "osw/console_bridge.hpp"
#include "osw/session_timing.hpp"
#include "osw/lap_analyzer.hpp"
#include "osw/web_server.hpp"
#include <atomic>
#include <chrono>
#include <thread>
#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include <cstdlib>
#define OSW_CHECK(cond) do { \
    if (!(cond)) { \
        std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " -> " #cond "\n"; \
        std::abort(); \
    } \
} while (0)
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <vector>

using namespace osw;

bool approx_eq(double a, double b, double eps = 1e-2) { return std::abs(a - b) < eps; }

void test_telemetry_math() {
    std::cout << "[RUN] test_telemetry_math...\n";
    OSW_CHECK(approx_eq(smooth_temp(0.0, 80.0), 80.0));
    OSW_CHECK(approx_eq(smooth_temp(80.0, 100.0, 0.25), 85.0));
    OSW_CHECK(approx_eq(smooth_temp(85.0, -5.0), 85.0));
    OSW_CHECK(approx_eq(smooth_temp(85.0, std::numeric_limits<double>::quiet_NaN()), 85.0));
    OSW_CHECK(approx_eq(smooth_temp(85.0, 350.0), 85.0));
    OSW_CHECK(approx_eq(smooth_temp(0.0, -10.0), 0.0));

    auto imo_fb = build_imo({0.0, 0.0, 0.0}, std::nullopt, 72.46);
    OSW_CHECK(approx_eq(imo_fb[0], 72.5) && approx_eq(imo_fb[1], 72.5) && approx_eq(imo_fb[2], 72.5));

    auto imo_real = build_imo({80.0, 80.0, 80.0}, std::array<double, 3>{100.0, 80.0, -1.0}, 70.0, 0.5);
    OSW_CHECK(approx_eq(imo_real[0], 90.0) && approx_eq(imo_real[1], 80.0) && approx_eq(imo_real[2], 80.0));

    TyreEmaFilter filter;
    OSW_CHECK(filter.filter(0, 80.0) == 80);
    OSW_CHECK(filter.filter(0, 100.0, 25.0, 0.5) == 90);
    OSW_CHECK(filter.filter(0, 140.0) == 140);
    OSW_CHECK(filter.filter(0, 176.0) == 150);
    OSW_CHECK(filter.filter(0, -5.0, 8.0) == 10);

    bool threw_oob = false;
    try {
        (void)filter.filter(4, 80.0);
    } catch (const std::out_of_range&) {
        threw_oob = true;
    }
    OSW_CHECK(threw_oob);
    std::cout << "[OK]  test_telemetry_math\n";
}

void test_ini_config() {
    std::cout << "[RUN] test_ini_config...\n";
    auto tmp_path = (std::filesystem::temp_directory_path() / "osw_test_config.ini").string();
    IniConfig cfg_w;
    cfg_w.set("network", "ip_display", "127.0.0.1");
    cfg_w.set("network", "porta_display", "20777");
    cfg_w.set("features", "enable_f1", "true");
    OSW_CHECK(cfg_w.save(tmp_path));
    IniConfig cfg_r;
    OSW_CHECK(cfg_r.load(tmp_path));
    OSW_CHECK(cfg_r.get("network", "ip_display") == "127.0.0.1");
    OSW_CHECK(cfg_r.get_int("network", "porta_display") == 20777);
    OSW_CHECK(cfg_r.get_bool("features", "enable_f1") == true);
    std::filesystem::remove(tmp_path);
    std::cout << "[OK]  test_ini_config\n";
}

void test_udp_and_router() {
    std::cout << "[RUN] test_udp_and_router...\n";
    UdpSocket rx_f1, rx_json, tx;
    rx_f1.set_non_blocking(true);
    rx_json.set_non_blocking(true);
    OSW_CHECK(rx_f1.bind("127.0.0.1", 39877));
    OSW_CHECK(rx_json.bind("127.0.0.1", 39878));

    MultiProtocolRouter router;
    router.configure(true, true, 39878, "", 115200);
    DashState st;
    st.gear = "5"; st.speed = 264; st.rpm = 11200; st.max_rpm = 12000; st.fuel = 28.5;

    router.send_frame(tx, "127.0.0.1", 39877, st, {{0x01, 0x02, 0x03, 0x04}});
    uint8_t f1_buf[16]{};
    OSW_CHECK(rx_f1.recv_from(f1_buf, sizeof(f1_buf)) == 4 && f1_buf[0] == 0x01);

    router.send_frame(tx, "127.0.0.1", 39877, st, {});
    char jbuf[512]{};
    auto nj = rx_json.recv_from(jbuf, sizeof(jbuf) - 1);
    OSW_CHECK(nj > 0 && std::string(jbuf, static_cast<size_t>(nj)).find("\"rpm\":11200") != std::string::npos);
    std::cout << "[OK]  test_udp_and_router\n";
}

void test_bridges() {
    std::cout << "[RUN] test_bridges (AC, LMU, R3E)...\n";
    UdpSocket sock; DashState st; std::mutex mtx;
    MultiProtocolRouter router; router.configure(false, false, 0, "", 115200);

    AcAceBridge ac; AcBasePacket ap{};
    ap.magic = {'A','C','S','M'}; ap.rpm = 7200; ap.max_rpm = 8500; ap.speed_f = 215.6f; ap.fuel_l = 42.5f;
    ac.process_packet(reinterpret_cast<const uint8_t*>(&ap), sizeof(ap), sock, "127.0.0.1", 20777, st, mtx, router);
    OSW_CHECK(st.rpm == 7200 && approx_eq(st.fuel, 42.5));

    LmuBridge lmu; LmuIncomingPacket lp{};
    lp.rpm_raw = 7850.0; lp.max_rpm_raw = 8600.0; lp.fuel_l = 36.2; lp.tc_val = 3; lp.flap_act = 1;
    lmu.process_packet(reinterpret_cast<const uint8_t*>(&lp), sizeof(lp), sock, "127.0.0.1", 20777, st, mtx, router);
    OSW_CHECK(st.rpm == 7850 && st.tc == 3 && approx_eq(st.fuel, 36.2));

    RrreBridge r3e; R3eBasePacket rp{};
    rp.magic = {'R','3','E','M'}; rp.rpm = 6900; rp.max_rpm = 8000; rp.speed_f = 198.2f; rp.fuel_l = 51.0f;
    r3e.process_packet(reinterpret_cast<const uint8_t*>(&rp), sizeof(rp), sock, "127.0.0.1", 20777, st, mtx, router);
    OSW_CHECK(st.rpm == 6900 && approx_eq(st.fuel, 51.0));
    std::cout << "[OK]  test_bridges (AC, LMU, R3E)\n";
}

void test_acc_and_pmr_bridges() {
    std::cout << "[RUN] test_acc_and_pmr_bridges...\n";
    UdpSocket sock; DashState st; std::mutex mtx;
    MultiProtocolRouter router; router.configure(false, false, 0, "", 115200);

    AccBridge acc;
    std::vector<uint8_t> reg(16, 0);
    reg.at(0) = 1; reg.at(5) = 1; int32_t cid = 42; std::memcpy(reg.data() + 1, &cid, 4);
    acc.process_packet(reg.data(), reg.size(), sock, "127.0.0.1", 20777, st, mtx, router);
    OSW_CHECK(acc.conn_id() == 42);

    std::vector<uint8_t> car_upd(64, 0);
    car_upd.at(0) = 3; uint16_t spd = 232; uint16_t pos = 4; uint16_t laps = 7;
    std::memcpy(car_upd.data() + 20, &spd, 2);
    std::memcpy(car_upd.data() + 22, &pos, 2);
    std::memcpy(car_upd.data() + 32, &laps, 2);
    acc.process_packet(car_upd.data(), car_upd.size(), sock, "127.0.0.1", 20777, st, mtx, router);
    OSW_CHECK(st.speed == 232 && st.pos == 4);

    PmrBridge pmr;
    std::vector<uint8_t> pmr_pkt(964, 0);
    pmr_pkt.at(0) = 2;
    float rpm = 7400.0f, max_rpm = 8500.0f, vel_ms = 60.0f, fuel = 33.5f;
    std::memcpy(pmr_pkt.data() + 616, &rpm, 4);
    std::memcpy(pmr_pkt.data() + 924, &max_rpm, 4);
    std::memcpy(pmr_pkt.data() + 140, &vel_ms, 4);
    std::memcpy(pmr_pkt.data() + 508, &fuel, 4);
    pmr.process_packet(pmr_pkt.data(), pmr_pkt.size(), sock, "127.0.0.1", 20777, st, mtx, router);
    OSW_CHECK(st.rpm == 7400 && st.max_rpm == 8500 && approx_eq(st.fuel, 33.5));

    std::cout << "[OK]  test_acc_and_pmr_bridges\n";
}

void test_wheel_tuner() {
    std::cout << "[RUN] test_wheel_tuner...\n";
    PedalCalib gas{};
    gas.code = 1;
    gas.cal_min = 1000;
    gas.cal_max = 11000;
    gas.dz_low = 0.05f;
    gas.dz_high = 0.05f;
    gas.gamma = 1.0f;

    gas.raw = 1200;
    OSW_CHECK(approx_eq(gas.compute_norm(), 0.0));
    gas.raw = 6000;
    OSW_CHECK(approx_eq(gas.compute_norm(), 0.5));
    gas.raw = 10800;
    OSW_CHECK(approx_eq(gas.compute_norm(), 1.0));

    gas.gamma = 2.0f;
    gas.raw = 6000;
    OSW_CHECK(approx_eq(gas.compute_norm(), 0.25));

    OSW_CHECK(WheelTuner::compute_soft_lock_level(270.0f, 540, 80) == 0);
    OSW_CHECK(WheelTuner::compute_soft_lock_level(277.5f, 540, 100) == 16000);
    OSW_CHECK(WheelTuner::compute_soft_lock_level(-300.0f, 540, 100) == 32000);

    auto tmp_path = (std::filesystem::temp_directory_path() / "osw_test_wheel.ini").string();
    IniConfig cfg;
    cfg.set("WHEEL_TUNER", "hw_angle_deg", "900");
    cfg.set("WHEEL_TUNER", "hw_torque_pct", "250");
    cfg.set("WHEEL_TUNER", "sw_offset_deg", "-12.50");
    cfg.set("WHEEL_TUNER", "pedal_1_min", "500");
    cfg.set("WHEEL_TUNER", "pedal_1_max", "40000");
    cfg.set("WHEEL_TUNER", "pedal_1_gamma", "1.45");

    WheelTuner wt;
    wt.load_from_config(cfg);
    OSW_CHECK(wt.hw_angle_deg == 900);
    OSW_CHECK(wt.hw_torque_pct == 100);
    OSW_CHECK(approx_eq(wt.sw_offset_deg, -12.5));
    OSW_CHECK(approx_eq(wt.live_deg(), 12.5));
    OSW_CHECK(wt.pedals[1].cal_min == 500 && wt.pedals[1].cal_max == 40000);
    OSW_CHECK(approx_eq(wt.pedals[1].gamma, 1.45));

    wt.save_to_config(cfg, tmp_path);
    IniConfig cfg2;
    OSW_CHECK(cfg2.load(tmp_path));
    OSW_CHECK(cfg2.get_int("WHEEL_TUNER", "hw_angle_deg") == 900);
    std::filesystem::remove(tmp_path);
    std::cout << "[OK]  test_wheel_tuner\n";
}

void test_console_bridge() {
    std::cout << "[RUN] test_console_bridge (GT7 Salsa20, F1, Forza)...\n";
    UdpSocket sock; DashState st; std::mutex mtx;
    MultiProtocolRouter router; router.configure(false, false, 0, "", 115200);
    ConsoleBridge cb;

    // 1. Pacchetti vuoti o troncati non devono alterare DashState
    cb.process_packet({}, sock, "127.0.0.1", 20777, st, mtx, router);
    std::vector<uint8_t> short_pkt(100, 0xFF);
    cb.process_packet(short_pkt, sock, "127.0.0.1", 20777, st, mtx, router);
    OSW_CHECK(st.packets == 0);

    // 2. GT7 Salsa20: costruiamo un pacchetto in chiaro "0S7G" e cifriamolo con Salsa20
    auto salsa20_xor = [](std::array<uint8_t, 296>& buf, uint32_t iv1) {
        auto rotl = [](uint32_t v, int c) { return (v << c) | (v >> (32 - c)); };
        static constexpr char kKey[] = "Simulator Interface Packet GT7 ver 0.0";
        std::array<uint32_t, 16> state{};
        state[0] = 0x61707865u; state[5] = 0x3320646Eu; state[10] = 0x79622D32u; state[15] = 0x6B206574u;
        for (size_t i = 0; i < 4; ++i) {
            std::memcpy(&state[1 + i], kKey + i * 4, 4);
            std::memcpy(&state[11 + i], kKey + 16 + i * 4, 4);
        }
        state[6] = iv1 ^ 0xDEADBEAFu; state[7] = iv1; state[9] = 0;
        for (size_t blk = 0; blk < 5; ++blk) {
            state[8] = static_cast<uint32_t>(blk);
            auto x = state;
            for (int r = 0; r < 10; ++r) {
                x[ 4] ^= rotl(x[ 0] + x[12],  7); x[ 8] ^= rotl(x[ 4] + x[ 0],  9);
                x[12] ^= rotl(x[ 8] + x[ 4], 13); x[ 0] ^= rotl(x[12] + x[ 8], 18);
                x[ 9] ^= rotl(x[ 5] + x[ 1],  7); x[13] ^= rotl(x[ 9] + x[ 5],  9);
                x[ 1] ^= rotl(x[13] + x[ 9], 13); x[ 5] ^= rotl(x[ 1] + x[13], 18);
                x[14] ^= rotl(x[10] + x[ 6],  7); x[ 2] ^= rotl(x[14] + x[10],  9);
                x[ 6] ^= rotl(x[ 2] + x[14], 13); x[10] ^= rotl(x[ 6] + x[ 2], 18);
                x[ 3] ^= rotl(x[15] + x[11],  7); x[ 7] ^= rotl(x[ 3] + x[15],  9);
                x[11] ^= rotl(x[ 7] + x[ 3], 13); x[15] ^= rotl(x[11] + x[ 7], 18);
                x[ 1] ^= rotl(x[ 0] + x[ 3],  7); x[ 2] ^= rotl(x[ 1] + x[ 0],  9);
                x[ 3] ^= rotl(x[ 2] + x[ 1], 13); x[ 0] ^= rotl(x[ 3] + x[ 2], 18);
                x[ 6] ^= rotl(x[ 5] + x[ 4],  7); x[ 7] ^= rotl(x[ 6] + x[ 5],  9);
                x[ 4] ^= rotl(x[ 7] + x[ 6], 13); x[ 5] ^= rotl(x[ 4] + x[ 7], 18);
                x[11] ^= rotl(x[10] + x[ 9],  7); x[ 8] ^= rotl(x[11] + x[10],  9);
                x[ 9] ^= rotl(x[ 8] + x[11], 13); x[10] ^= rotl(x[ 9] + x[ 8], 18);
                x[12] ^= rotl(x[15] + x[14],  7); x[13] ^= rotl(x[12] + x[15],  9);
                x[14] ^= rotl(x[13] + x[12], 13); x[15] ^= rotl(x[14] + x[13], 18);
            }
            for (size_t i = 0; i < 16; ++i) {
                uint32_t w = x[i] + state[i];
                for (size_t b = 0; b < 4 && blk * 64 + i * 4 + b < 296; ++b)
                    buf[blk * 64 + i * 4 + b] ^= static_cast<uint8_t>((w >> (b * 8)) & 0xFFu);
            }
        }
    };

    std::array<uint8_t, 296> gt7{};
    uint32_t magic = 0x47375330u, iv1 = 0x12345678u;
    float spd_ms = 50.0f, rpm = 7600.0f, fuel = 41.2f;
    uint16_t max_rpm = 8500;
    std::memcpy(gt7.data() + 0x00, &magic, 4);
    std::memcpy(gt7.data() + 0x3C, &rpm, 4);
    std::memcpy(gt7.data() + 0x44, &fuel, 4);
    std::memcpy(gt7.data() + 0x4C, &spd_ms, 4);
    std::memcpy(gt7.data() + 0x8A, &max_rpm, 2);
    gt7[0x90] = 0x44; // 4a marcia
    salsa20_xor(gt7, iv1);
    std::memcpy(gt7.data() + 0x40, &iv1, 4); // IV in chiaro a 0x40

    cb.process_packet(gt7, sock, "127.0.0.1", 20777, st, mtx, router);
    OSW_CHECK(st.sim == "GT7 (PS5)" && st.speed == 180 && st.rpm == 7600 && st.gear == "4");

    // 3. Forza Motorsport/Horizon (conversione F -> C gomme e NaN safety)
    std::vector<uint8_t> forza(311, 0);
    float f_max = 9000.0f, f_rpm = 6750.0f, f_spd = 70.0f, f_tfl = 176.0f; // 176F = 80C
    std::memcpy(forza.data() + 8, &f_max, 4);
    std::memcpy(forza.data() + 16, &f_rpm, 4);
    std::memcpy(forza.data() + 244, &f_spd, 4);
    std::memcpy(forza.data() + 256, &f_tfl, 4);
    forza[307] = 5;
    cb.process_packet(forza, sock, "127.0.0.1", 20777, st, mtx, router);
    OSW_CHECK(st.sim == "Forza (Console)" && st.speed == 252 && st.gear == "5" && approx_eq(st.tyre_fl, 80.0));

    std::cout << "[OK]  test_console_bridge\n";
}

void test_session_timing() {
    std::cout << "[RUN] test_session_timing...\n";
    OSW_CHECK(SessionTimingEngine::format_lap_time(0.0) == "--:--.---");
    OSW_CHECK(SessionTimingEngine::format_lap_time(108.456) == "1:48.456");
    OSW_CHECK(SessionTimingEngine::format_lap_time(54.120) == "54.120");

    SessionTimingEngine eng;
    DashState st{};
    st.sim = "Assetto Corsa Competizione";
    st.track = "Autodromo Nazionale Monza - Endurance 24H Layout Very Long Name Test";
    st.car = "Ferrari 296 GT3 \"AF Corse\"";
    st.lap = 1; st.fuel = 50.0; st.speed = 278; st.lap_valid = true;
    st.tyre_fl = 82.0; st.tyre_fr = 84.0; st.tyre_rl = 80.0; st.tyre_rr = 81.0;
    eng.update(st);

    // Settori giro 1 -> completamento giro 1 (1:48.000)
    st.s1 = 34.0; st.s2 = 38.0; st.speed = 284;
    eng.update(st);
    st.lap = 2; st.last_lap = 108.0; st.s3 = 36.0; st.fuel = 47.2;
    eng.update(st);

    // Giro 2 invalido (taglio pista) piu veloce (1:46.500): non deve battere best_lap!
    st.s1 = 33.2; st.s2 = 37.5; st.lap_valid = false;
    eng.update(st);
    st.lap = 3; st.last_lap = 106.5; st.s3 = 35.8; st.fuel = 44.5; st.lap_valid = true;
    eng.update(st);

    // Giro 3 valido con S1 migliore (33.5) ma giro totale 1:48.2 -> theoretical_best = 33.5 + 38.0 + 36.0 = 107.5
    st.s1 = 33.5; st.s2 = 38.5;
    eng.update(st);
    st.lap = 4; st.last_lap = 108.2; st.s3 = 36.2; st.fuel = 41.8;
    eng.update(st);

    const auto& sum = eng.summary();
    OSW_CHECK(sum.laps.size() == 3);
    OSW_CHECK(sum.valid_laps_count == 2);
    OSW_CHECK(approx_eq(sum.best_lap_s, 108.0));
    OSW_CHECK(approx_eq(sum.theoretical_best_s, 107.5));
    OSW_CHECK(approx_eq(sum.laps[0].fuel_used_l, 2.8));
    OSW_CHECK(sum.laps[0].top_speed_kmh == 284);
    OSW_CHECK(sum.consistency_pct > 99.0);

    // JSON non troncato con escape corretto + CSV export
    const std::string js = eng.to_json();
    OSW_CHECK(js.back() == '}' && js.find("\\\"AF Corse\\\"") != std::string::npos);

    auto csv_path = std::filesystem::temp_directory_path() / "osw_test_laps.csv";
    OSW_CHECK(eng.export_csv(csv_path));
    OSW_CHECK(std::filesystem::exists(csv_path));
    std::filesystem::remove(csv_path);

    // Restart session (st.lap torna a 1)
    st.lap = 1; st.last_lap = 0.0;
    eng.update(st);
    OSW_CHECK(eng.summary().laps.empty());

    std::cout << "[OK]  test_session_timing\n";
}

void test_lap_analyzer() {
    std::cout << "[RUN] test_lap_analyzer...\n";
    LapAnalyzer la;
    DashState st{};
    st.sim = "Le Mans Ultimate";
    st.lap = 1; st.fuel = 60.0; st.speed = 250; st.lap_valid = true;
    st.brake_fl = 120.0; // freni freddi -> brake_warn = 1
    st.lap_dist = 100.0; st.cur_lap = 2.0;
    la.update(st);
    OSW_CHECK(st.brake_warn == 1 && st.top_speed == 250);

    st.brake_fr = 760.0; // surriscaldamento -> brake_warn = 2
    for (int m = 500; m <= 4990; m += 250) {
        st.lap_dist = static_cast<double>(m);
        st.cur_lap = static_cast<double>(m) * 0.02; // 20s ogni 1000m -> 50.0s a 2500m
        la.update(st);
    }
    OSW_CHECK(st.brake_warn == 2);

    // Completamento giro 1 (100.0s su 5000m)
    st.lap = 2; st.last_lap = 100.0; st.cur_lap = 0.2; st.fuel = 57.0;
    la.update(st);
    st.lap_dist = 10.0;
    la.update(st);

    // Nel giro 2 a meta pista (2500m) siamo 0.8s piu lenti rispetto al giro 1 (50.8s vs 50.0s)
    st.lap_dist = 2500.0; st.cur_lap = 50.8;
    la.update(st);
    OSW_CHECK(st.delta_t > 0.5 && st.delta_t < 1.2);

    std::filesystem::remove("logs/telemetry_laps.csv");
    std::cout << "[OK]  test_lap_analyzer\n";
}

void test_webserver_concurrency() {
    std::cout << "[RUN] test_webserver_concurrency...\n";
    DashState st{};
    std::mutex mtx;
    st.sim = "Assetto Corsa Competizione";
    st.track = "monza";
    st.car = "ferrari_296_gt3";
    st.lap = 1;
    st.fuel = 45.0;

    LiveDashServer srv(st, mtx, "web");
    OSW_CHECK(srv.start(39880));
    OSW_CHECK(srv.is_running());

    std::atomic<bool> stop_flag{false};
    std::thread telemetry_writer([&]() {
        int tick = 0;
        while (!stop_flag.load(std::memory_order_acquire)) {
            {
                std::lock_guard<std::mutex> lk(mtx);
                st.rpm = 6500 + (tick % 2000);
                st.speed = 180 + (tick % 90);
                st.cur_lap += 0.01;
                st.lap_dist += 6.0;
                st.packets++;
            }
            ++tick;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    });

#ifndef _WIN32
    int ok_http = 0;
    for (int i = 0; i < 6; ++i) {
        int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd >= 0) {
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(39880);
            ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
            if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
                const std::string req = (i % 2 == 0)
                    ? "GET /api/telemetry HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"
                    : "GET /api/timing_pro HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
                (void)::send(fd, req.data(), req.size(), 0);
                char buf[1024]{};
                ssize_t n = ::recv(fd, buf, sizeof(buf) - 1, 0);
                if (n > 0 && std::string(buf, static_cast<size_t>(n)).find("200 OK") != std::string::npos) {
                    ++ok_http;
                }
            }
            ::close(fd);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
    }
    OSW_CHECK(ok_http >= 4);
#endif

    stop_flag.store(true, std::memory_order_release);
    telemetry_writer.join();
    srv.stop();
    OSW_CHECK(!srv.is_running());
    std::filesystem::remove("logs/telemetry_laps.csv");
    std::cout << "[OK]  test_webserver_concurrency\n";
}

int main() {
    test_telemetry_math();
    test_ini_config();
    test_udp_and_router();
    test_bridges();
    test_acc_and_pmr_bridges();
    test_wheel_tuner();
    test_console_bridge();
    test_session_timing();
    test_lap_analyzer();
    test_webserver_concurrency();
    std::cout << "\n>>> TUTTI I TEST SUPERATI CON SUCCESSO! <<<\n";
    return 0;
}
