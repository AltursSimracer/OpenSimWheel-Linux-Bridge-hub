#include <gtest/gtest.h>
#include "core/ini_config.hpp"
#include <cstdio>
#include <fstream>

using namespace telemetry::core;

TEST(IniConfigTest, SavesAndLoadsHubSettingsRoundTrip) {
    const std::string tmp_file = "test_temp_config.ini";

    HubSettings original{};
    original.language = "en";
    original.target_ip = "192.168.1.55";
    original.target_udp_port = 20778;
    original.shift_led_pct = 92;
    original.enable_f1_udp = false;

    IniConfig writer;
    writer.apply_hub_settings(original);
    ASSERT_TRUE(writer.save(tmp_file));

    IniConfig reader;
    ASSERT_TRUE(reader.load(tmp_file));
    const HubSettings loaded = reader.to_hub_settings();

    EXPECT_EQ(loaded.language, "en");
    EXPECT_EQ(loaded.target_ip, "192.168.1.55");
    EXPECT_EQ(loaded.target_udp_port, 20778);
    EXPECT_EQ(loaded.shift_led_pct, 92);
    EXPECT_FALSE(loaded.enable_f1_udp);

    std::remove(tmp_file.c_str());
}

TEST(IniConfigTest, ClampsInvalidValuesSafely) {
    const std::string tmp_file = "test_corrupt_config.ini";
    {
        std::ofstream out(tmp_file);
        out << "[HARDWARE]\n";
        out << "volante_porta_udp = -500\n";
        out << "[NETWORK]\n";
        out << "shift_pct = 150\n";
    }

    IniConfig cfg;
    ASSERT_TRUE(cfg.load(tmp_file));
    const HubSettings s = cfg.to_hub_settings();

    EXPECT_EQ(s.target_udp_port, 1024); // Clampato al minimo sicuro
    EXPECT_EQ(s.shift_led_pct, 99);     // Clampato al massimo sicuro

    std::remove(tmp_file.c_str());
}
