#include <gtest/gtest.h>
#include "device/wheels/multi_wheel_protocol.hpp"
#include "device/wheels/multi_wheel_hid_device.hpp"

using namespace telemetry;
using namespace telemetry::device::wheels;

TEST(MultiWheelProtocolTest, DetectsSupportedBrandsFromUevent) {
    EXPECT_EQ(MultiWheelProtocol::detect_from_uevent("HID_ID=0003:0000046D:0000C24F"), WheelBrand::Logitech);
    EXPECT_EQ(MultiWheelProtocol::detect_from_uevent("HID_ID=0003:00000EB7:00000005"), WheelBrand::Fanatec);
    EXPECT_EQ(MultiWheelProtocol::detect_from_uevent("HID_ID=0003:0000346E:00000002"), WheelBrand::Moza);
    EXPECT_EQ(MultiWheelProtocol::detect_from_uevent("HID_ID=0003:00003670:00000500"), WheelBrand::Simagic);
    EXPECT_EQ(MultiWheelProtocol::detect_from_uevent("HID_ID=0003:00001234:00005678"), WheelBrand::None);
}

TEST(MultiWheelProtocolTest, EncodesLogitechAndMozaRevLedsCorrectly) {
    TelemetryFrame frame{};
    frame.led_pct = 100;

    const auto logi = MultiWheelProtocol::encode_telemetry(WheelBrand::Logitech, frame);
    ASSERT_EQ(logi.length, 8U);
    EXPECT_EQ(logi.data[1], 0xF8);
    EXPECT_EQ(logi.data[2], 0x12);
    EXPECT_EQ(logi.data[3], 0x1F); // Tutte e 5 le coppie accese

    const auto moza = MultiWheelProtocol::encode_telemetry(WheelBrand::Moza, frame);
    ASSERT_EQ(moza.length, 16U);
    EXPECT_EQ(moza.data[0], 0x01);
    EXPECT_EQ(moza.data[1], 0x10);
    EXPECT_EQ(moza.data[2], 0xFF); // Primi 8 LED
    EXPECT_EQ(moza.data[3], 0x03); // Ultimi 2 LED (10 totali)
}

TEST(MultiWheelDeviceTest, HandlesMissingHardwareGracefully) {
    MultiWheelHidDevice dev;
    if (!dev.is_connected()) {
        EXPECT_FALSE(dev.open());
    }
}
