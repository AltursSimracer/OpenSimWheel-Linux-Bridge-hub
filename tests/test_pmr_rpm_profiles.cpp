#include "led_calibration_api.hpp"
#include "pmr_telemetry_decoder.hpp"
#include <cassert>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>

namespace {

void writeFloatLE(uint8_t* dst, float val) {
    std::memcpy(dst, &val, sizeof(float));
}

void writeUint32LE(uint8_t* dst, uint32_t val) {
    std::memcpy(dst, &val, sizeof(uint32_t));
}

std::vector<uint8_t> buildMockPacket0x02(
    std::size_t packet_size,
    uint32_t participant_id,
    float current_rpm,
    float max_rpm_at_44,
    float max_rpm_at_40
) {
    std::vector<uint8_t> pkt(packet_size, 0x00);
    pkt[0] = 0x02;
    writeUint32LE(pkt.data() + 2, participant_id);
    writeFloatLE(pkt.data() + (packet_size - 348), current_rpm);
    writeFloatLE(pkt.data() + (packet_size - 44), max_rpm_at_44);
    writeFloatLE(pkt.data() + (packet_size - 40), max_rpm_at_40);
    return pkt;
}

void testCarClassification() {
    assert(PmrTelemetryMapper::classifyFromName("Porsche 911 GT3 R") == PmrCarClass::GT3);
    assert(PmrTelemetryMapper::classifyFromName("Oreca 07 LMP2") == PmrCarClass::Prototype);
    assert(PmrTelemetryMapper::classifyFromName("Hypercar LMH") == PmrCarClass::Prototype);
    assert(PmrTelemetryMapper::classifyFromName("Road Trackday Coupe") == PmrCarClass::Road);
    assert(PmrTelemetryMapper::classifyFromName("Unknown Formula") == PmrCarClass::Default);
}

void testGt3VsPrototypeTailOffsets() {
    PmrTelemetryMapper mapper;
    LedBarState state{};
    float last_rpm = 0.0f;

    auto gt3_pkt = buildMockPacket0x02(420, 7, 7280.0f, 8000.0f, 12000.0f);
    assert(decodePmrPacket0x02(gt3_pkt.data(), gt3_pkt.size(), 7, PmrCarClass::GT3, mapper, last_rpm, state));
    assert(state.max_rpm == 8000.0f);
    assert(state.lit_leds == 15);
    assert(state.shift_flash == true);

    last_rpm = 0.0f;
    auto proto_pkt = buildMockPacket0x02(512, 7, 10120.0f, 7500.0f, 11000.0f);
    assert(decodePmrPacket0x02(proto_pkt.data(), proto_pkt.size(), 7, PmrCarClass::Prototype, mapper, last_rpm, state));
    assert(state.max_rpm == 11000.0f);
    assert(state.lit_leds == 15);
    assert(state.shift_flash == true);
}

void testPlayerFilterAndDeadband() {
    PmrTelemetryMapper mapper;
    LedBarState state{};
    float last_rpm = 5000.0f;

    auto ai_pkt = buildMockPacket0x02(400, 99, 7900.0f, 8000.0f, 8000.0f);
    assert(!decodePmrPacket0x02(ai_pkt.data(), ai_pkt.size(), 7, PmrCarClass::GT3, mapper, last_rpm, state));
    assert(last_rpm == 5000.0f);

    auto small_delta_pkt = buildMockPacket0x02(400, 7, 5003.0f, 8000.0f, 8000.0f);
    assert(decodePmrPacket0x02(small_delta_pkt.data(), small_delta_pkt.size(), 7, PmrCarClass::GT3, mapper, last_rpm, state));
    assert(state.current_rpm == 5000.0f);

    auto large_delta_pkt = buildMockPacket0x02(400, 7, 5006.0f, 8000.0f, 8000.0f);
    assert(decodePmrPacket0x02(large_delta_pkt.data(), large_delta_pkt.size(), 7, PmrCarClass::GT3, mapper, last_rpm, state));
    assert(state.current_rpm == 5006.0f);
}

void testRuntimeSliderOverride() {
    PmrTelemetryMapper mapper;
    LedBarState state{};
    float last_rpm = 0.0f;

    mapper.setRuntimeOverride(true, 0.50f, 0.85f, 40);

    auto pkt = buildMockPacket0x02(400, 7, 8500.0f, 9000.0f, 10000.0f);
    assert(decodePmrPacket0x02(pkt.data(), pkt.size(), 7, PmrCarClass::GT3, mapper, last_rpm, state));
    assert(state.max_rpm == 10000.0f);
    assert(state.lit_leds == 15);
    assert(state.shift_flash == true);
}

void testCalibrationJsonPersistence() {
    namespace fs = std::filesystem;
    const fs::path temp_json = fs::temp_directory_path() / "osw_test_led_calibration.json";
    std::error_code ec;
    fs::remove(temp_json, ec);

    // 1. Prima istanza: salva configurazione tramite POST e poi viene distrutta
    {
        PmrTelemetryMapper mapper_a;
        LedCalibrationApiController api_a(mapper_a, temp_json);

        const std::string res = api_a.handlePost(
            R"({"override_enabled":true,"start_pct":48,"shift_pct":88,"tail_offset":40})"
        );
        assert(res.find(R"("status":"ok")") != std::string::npos);
        assert(fs::exists(temp_json));
    }

    // 2. Seconda istanza (simula riavvio Hub): ricarica automaticamente dal file JSON
    {
        PmrTelemetryMapper mapper_b;
        LedCalibrationApiController api_b(mapper_b, temp_json);

        const std::string loaded = api_b.handleGet();
        assert(loaded == R"({"override_enabled":true,"start_pct":48,"shift_pct":88,"tail_offset":40})");

        // Verifica che anche il mapper C++ abbia ereditato i valori caricati (8800 / 10000 = 0.88 -> 15 LED)
        LedBarState state{};
        float last_rpm = 0.0f;
        auto pkt = buildMockPacket0x02(400, 7, 8800.0f, 9000.0f, 10000.0f);
        assert(decodePmrPacket0x02(pkt.data(), pkt.size(), 7, PmrCarClass::GT3, mapper_b, last_rpm, state));
        assert(state.max_rpm == 10000.0f);
        assert(state.lit_leds == 15);
        assert(state.shift_flash == true);
    }

    fs::remove(temp_json, ec);
}

} // namespace

int main() {
    testCarClassification();
    testGt3VsPrototypeTailOffsets();
    testPlayerFilterAndDeadband();
    testRuntimeSliderOverride();
    testCalibrationJsonPersistence();
    std::cout << "[OK] Tutti i test PMR RPM Profiles, Decoder & Persistenza JSON superati.\n";
    return 0;
}
