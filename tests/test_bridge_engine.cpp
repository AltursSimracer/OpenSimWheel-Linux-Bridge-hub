#include <gtest/gtest.h>
#include "core/bridge_engine.hpp"
#include "device/pxn/pxn_hid_device.hpp"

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
    telemetry::TelemetryFrame last_frame{};
    int send_count{0};

    std::string_view device_name() const noexcept override { return "MockOSW"; }
    bool open() override { return true; }
    void close() noexcept override {}
    bool send(const telemetry::TelemetryFrame& frame) override {
        last_frame = frame;
        ++send_count;
        return true;
    }
};

} // namespace

TEST(BridgeEngineTest, ForwardsValidFrameToDevice) {
    MockSource sim;
    MockDevice wheel;
    telemetry::core::BridgeEngine bridge(sim, wheel);

    telemetry::TelemetryFrame f{};
    f.speed_kmh = 240.0f;
    f.rpm = 8500.0f;
    f.gear = 5;
    f.packet_id = 42;
    sim.next_frame = f;

    EXPECT_TRUE(bridge.tick());
    EXPECT_EQ(wheel.send_count, 1);
    EXPECT_EQ(wheel.last_frame.gear, 5);
    EXPECT_EQ(wheel.last_frame.packet_id, 42U);
}

TEST(BridgeEngineTest, DoesNothingWhenNoPacketAvailable) {
    MockSource sim;
    MockDevice wheel;
    telemetry::core::BridgeEngine bridge(sim, wheel);

    EXPECT_FALSE(bridge.tick());
    EXPECT_EQ(wheel.send_count, 0);
}

TEST(PxnHidDeviceTest, OpensRealHardwareIfPresentOrFailsGracefully) {
    telemetry::device::pxn::PxnHidDevice dev(94);
    EXPECT_EQ(dev.device_name(), "PXN_VD10_GT_ONE_HID");
    const bool opened = dev.open();
    EXPECT_EQ(opened, dev.is_connected());
    dev.close();
    EXPECT_FALSE(dev.is_connected());
}
