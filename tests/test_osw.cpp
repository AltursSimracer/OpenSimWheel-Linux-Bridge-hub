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
#include <cassert>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <mutex>

using namespace osw;

bool approx_eq(double a, double b, double eps = 1e-2) { return std::abs(a - b) < eps; }

void test_telemetry_math() {
    std::cout << "[RUN] test_telemetry_math...\n";
    assert(approx_eq(smooth_temp(0.0, 80.0), 80.0));
    assert(approx_eq(smooth_temp(80.0, 100.0, 0.25), 85.0));
    assert(approx_eq(smooth_temp(85.0, -5.0), 85.0));
    (void)build_imo({0.0, 0.0, 0.0}, std::nullopt, 72.46);
    assert(approx_eq(imo_fb[0], 72.5) && approx_eq(imo_fb[1], 72.5) && approx_eq(imo_fb[2], 72.5));
    TyreEmaFilter filter;
    assert(filter.filter(0, 80.0) == 80);
    assert(filter.filter(0, 100.0, 25.0, 0.5) == 90);
    assert(filter.filter(0, 140.0) == 140);
    std::cout << "[OK]  test_telemetry_math\n";
}

void test_ini_config() {
    std::cout << "[RUN] test_ini_config...\n";
    auto tmp_path = (std::filesystem::temp_directory_path() / "osw_test_config.ini").string();
    IniConfig cfg_w;
    cfg_w.set("network", "ip_display", "127.0.0.1");
    cfg_w.set("network", "porta_display", "20777");
    cfg_w.set("features", "enable_f1", "true");
    assert(cfg_w.save(tmp_path));
    IniConfig cfg_r;
    assert(cfg_r.load(tmp_path));
    assert(cfg_r.get("network", "ip_display") == "127.0.0.1");
    assert(cfg_r.get_int("network", "porta_display") == 20777);
    assert(cfg_r.get_bool("features", "enable_f1") == true);
    std::filesystem::remove(tmp_path);
    std::cout << "[OK]  test_ini_config\n";
}

void test_udp_and_router() {
    std::cout << "[RUN] test_udp_and_router...\n";
    UdpSocket rx_f1, rx_json, tx;
    rx_f1.set_non_blocking(true);
    rx_json.set_non_blocking(true);
    assert(rx_f1.bind("127.0.0.1", 39877));
    assert(rx_json.bind("127.0.0.1", 39878));

    MultiProtocolRouter router;
    router.configure(true, true, 39878, "", 115200);
    DashState st;
    st.gear = "5"; st.speed = 264; st.rpm = 11200; st.max_rpm = 12000; st.fuel = 28.5;

    router.send_frame(tx, "127.0.0.1", 39877, st, {{0x01, 0x02, 0x03, 0x04}});
    
    assert(rx_f1.recv_from(f1_buf, sizeof(f1_buf)) == 4 && f1_buf[0] == 0x01);

    router.send_frame(tx, "127.0.0.1", 39877, st, {});
    char jbuf[512]{};
    (void)rx_json.recv_from(jbuf, sizeof(jbuf) - 1);
    assert(nj > 0 && std::string(jbuf, nj).find("OSW_OPEN_TELEMETRY_V1") != std::string::npos);
    std::cout << "[OK]  test_udp_and_router\n";
}

void test_bridges() {
    std::cout << "[RUN] test_bridges (AC, LMU, R3E)...\n";
    UdpSocket sock; DashState st; std::mutex mtx;
    MultiProtocolRouter router; router.configure(false, false, 0, "", 115200);

    AcAceBridge ac; AcBasePacket ap{};
    ap.magic = {'A','C','S','M'}; ap.rpm = 7200; ap.max_rpm = 8500; ap.speed_f = 215.6f; ap.fuel_l = 42.5f;
    ac.process_packet(reinterpret_cast<const uint8_t*>(&ap), sizeof(ap), sock, "127.0.0.1", 20777, st, mtx, router);
    assert(st.rpm == 7200 && approx_eq(st.fuel, 42.5));

    LmuBridge lmu; LmuIncomingPacket lp{};
    lp.rpm_raw = 7850.0; lp.max_rpm_raw = 8600.0; lp.fuel_l = 36.2; lp.tc_val = 3; lp.flap_act = 1;
    lmu.process_packet(reinterpret_cast<const uint8_t*>(&lp), sizeof(lp), sock, "127.0.0.1", 20777, st, mtx, router);
    assert(st.rpm == 7850 && st.tc == 3 && approx_eq(st.fuel, 36.2));

    RrreBridge r3e; R3eBasePacket rp{};
    rp.magic = {'R','3','E','M'}; rp.rpm = 6900; rp.max_rpm = 8000; rp.speed_f = 198.2f; rp.fuel_l = 51.0f;
    r3e.process_packet(reinterpret_cast<const uint8_t*>(&rp), sizeof(rp), sock, "127.0.0.1", 20777, st, mtx, router);
    assert(st.rpm == 6900 && approx_eq(st.fuel, 51.0));
    std::cout << "[OK]  test_bridges (AC, LMU, R3E)\n";
}


void test_acc_and_pmr_bridges() {
    std::cout << "[RUN] test_acc_and_pmr_bridges...\n";
    UdpSocket sock; DashState st; std::mutex mtx;
    MultiProtocolRouter router; router.configure(false, false, 0, "", 115200);

    // 1. ACC Bridge: REGISTRATION_RESULT (msg_type = 1) + REALTIME_CAR_UPDATE (msg_type = 3)
    AccBridge acc;
    std::vector<uint8_t> reg(16, 0);
    reg.at(0) = 1; int32_t cid = 42; std::memcpy(reg.data() + 1, &cid, 4);
    acc.process_packet(reg.data(), reg.size(), sock, "127.0.0.1", 20777, st, mtx, router);
    assert(acc.conn_id() == 42);

    std::vector<uint8_t> car_upd(64, 0);
    car_upd.at(0) = 3; uint16_t spd = 232; uint16_t pos = 4; uint16_t laps = 7;
    std::memcpy(car_upd.data() + 20, &spd, 2);
    std::memcpy(car_upd.data() + 22, &pos, 2);
    std::memcpy(car_upd.data() + 32, &laps, 2);
    acc.process_packet(car_upd.data(), car_upd.size(), sock, "127.0.0.1", 20777, st, mtx, router);
    assert(st.speed == 232 && st.pos == 4);

    // 2. PMR Bridge: Pacchetto telemetria 964 byte
    PmrBridge pmr;
    std::vector<uint8_t> pmr_pkt(964, 0);
    float rpm = 7400.0f, max_rpm = 8500.0f, vel_ms = 60.0f, fuel = 33.5f;
    std::memcpy(pmr_pkt.data() + 616, &rpm, 4);
    std::memcpy(pmr_pkt.data() + 924, &max_rpm, 4);
    std::memcpy(pmr_pkt.data() + 140, &vel_ms, 4);
    std::memcpy(pmr_pkt.data() + 508, &fuel, 4);
    pmr.process_packet(pmr_pkt.data(), pmr_pkt.size(), sock, "127.0.0.1", 20777, st, mtx, router);
    assert(st.rpm == 7400 && st.max_rpm == 8500 && approx_eq(st.fuel, 33.5));

    std::cout << "[OK]  test_acc_and_pmr_bridges\n";
}

int main() {
    test_telemetry_math();
    test_ini_config();
    test_udp_and_router();
    test_bridges();
    test_acc_and_pmr_bridges();
    std::cout << "\n>>> TUTTI I TEST SUPERATI CON SUCCESSO! <<<\n";
    return 0;
}
