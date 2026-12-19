#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace osw {

enum class DashWidgetType : int {
    RpmLedBar = 0,
    GearBox = 1,
    SpeedBox = 2,
    RpmBox = 3,
    FuelBox = 4,
    TyresFourBox = 5,
    PedalsBar = 6,
    LapTimesBox = 7,
    ElectronicsBox = 8
};

struct DashWidget {
    int id{0};
    DashWidgetType type{DashWidgetType::SpeedBox};
    std::string label{"SPEED"};
    float x{40.0f};
    float y{40.0f};
    float w{180.0f};
    float h{90.0f};
    float font_scale{1.4f};
    uint32_t accent_rgba{0xFF38BDF8}; // ABGR ImGui
};

struct DashTemplate {
    std::string name{"GT3_Pro"};
    float canvas_w{800.0f};
    float canvas_h{480.0f};
    std::vector<DashWidget> widgets;

    bool save_to_ini(const std::filesystem::path& path) const;
    bool load_from_ini(const std::filesystem::path& path);
    static DashTemplate make_default_gt3();
    static DashTemplate make_default_formula();
};

[[nodiscard]] const char* widget_type_name(DashWidgetType t) noexcept;

} // namespace osw
