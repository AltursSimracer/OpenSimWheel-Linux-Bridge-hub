#include <gtest/gtest.h>
#include "core/bridge_engine.hpp"

namespace {

class MockSource : public telemetry::core::ITelemetrySource {
public:
    std::optional<telemetry::TelemetryFrame> next_frame;

    std::string_view name() const noexcept override { return "MockSim"; }
    bool connect() override { return true; }
    void disconnect() noexcept override {}
    std::optional<telemetry::TelemetryFrame> poll() override { return next_frame; }
};

class MockDevice : public telemetry::device::IDeviceOutput {
public:
    telemetry::device::OswCommand last_cmd{};
    int send_count{0};

    std::string_view device_name() const noexcept override { return "MockOSW"; }
    bool open() override { return true; }
    void close() noexcept override {}
    bool send(const telemetry::device::OswCommand& cmd) override {
        last_cmd = cmd;
        ++send_count;
        return true;
    }
};

} // namespace

TEST(BridgeEngineTest, ForwardsValidFrameToDevice) {
    MockSource sim;
    MockDevice wheel;
    telemetry::core::BridgeEngine bridge(sim, wheel);

    sim.next_frame = telemetry::TelemetryFrame{
        .speed_kmh = 240.0f,
        .rpm = 8500.0f,
        .gear = 5,
        .throttle = 1.0f,
        .brake = 0.0f,
        .packet_id = 42
    };

    EXPECT_TRUE(bridge.tick());
    EXPECT_EQ(wheel.send_count, 1);
    EXPECT_EQ(wheel.last_cmd.rpm_leds_mask, 0xFFFF);
    EXPECT_EQ(wheel.last_cmd.gear_display, 5);
}

TEST(BridgeEngineTest, DoesNothingWhenNoPacketAvailable) {
    MockSource sim;
    MockDevice wheel;
    telemetry::core::BridgeEngine bridge(sim, wheel);

    EXPECT_FALSE(bridge.tick());
    EXPECT_EQ(wheel.send_count, 0);
}
