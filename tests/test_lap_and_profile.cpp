#include <filesystem>
#include <gtest/gtest.h>
#include "core/lap_and_profile.hpp"
#include <cstdio>
#include <fstream>

using namespace telemetry;
using namespace telemetry::core;

TEST(LapAndProfileTest, RecordsCompletedLapComputesDeltaAndExportsCsv) {
    LapTelemetryTracker tracker;
    TelemetryFrame f{};
    f.speed_kmh = 180.0f;
    f.rpm = 7500.0f;

    // Giro 1: 80.0 secondi
    f.lap_distance_m = 50.0f;
    tracker.update(f, 100.0);
    f.lap_distance_m = 1500.0f;
    tracker.update(f, 140.0);
    f.lap_distance_m = 10.0f; // Taglio traguardo
    tracker.update(f, 180.0);

    ASSERT_EQ(tracker.history().size(), 1u);
    EXPECT_NEAR(tracker.best_lap_time_sec(), 80.0, 0.01);
    EXPECT_TRUE(tracker.history()[0].is_best);

    // Giro 2: 81.5 secondi (+1.5s rispetto al best)
    f.lap_distance_m = 1500.0f;
    tracker.update(f, 221.0);
    EXPECT_GT(tracker.live_delta_sec(), 0.5);

    f.lap_distance_m = 10.0f;
    tracker.update(f, 261.5);
    ASSERT_EQ(tracker.history().size(), 2u);
    EXPECT_NEAR(tracker.history()[1].delta_to_best_sec, 1.5, 0.01);

    const std::string csv_path = (std::filesystem::temp_directory_path() / "osw_test_laps.csv").string();
    ASSERT_TRUE(tracker.export_csv(csv_path));
    std::ifstream in(csv_path);
    std::string header;
    std::getline(in, header);
    EXPECT_EQ(header, "Lap,LapTimeSec,DeltaToBestSec,MaxSpeedKmh,BestLap");
    std::remove(csv_path.c_str());
}

TEST(LapAndProfileTest, ResolvesAutoSteeringAngleForSimCategory) {
    const auto f1 = AutoProfileManager::resolve_for_source("F1 Console (2024)", 13000.0f);
    EXPECT_EQ(f1.steering_angle_deg, 360);
    EXPECT_EQ(f1.shift_led_pct, 96);

    const auto gt3 = AutoProfileManager::resolve_for_source("ACC (UDP 9001)", 8500.0f);
    EXPECT_EQ(gt3.steering_angle_deg, 540);

    const auto truck = AutoProfileManager::resolve_for_source("ETS2 / ATS (SCS Truck)", 2200.0f);
    EXPECT_EQ(truck.steering_angle_deg, 900);
}
