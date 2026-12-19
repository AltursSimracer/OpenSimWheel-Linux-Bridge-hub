#include "osw/dash_layout.hpp"
#include "osw/ini_config.hpp"

#include <cstdio>

namespace osw {

const char* widget_type_name(DashWidgetType t) noexcept {
    switch (t) {
        case DashWidgetType::RpmLedBar:      return "RPM LED Bar";
        case DashWidgetType::GearBox:        return "Gear Indicator";
        case DashWidgetType::SpeedBox:       return "Speed (km/h)";
        case DashWidgetType::RpmBox:         return "RPM Digital";
        case DashWidgetType::FuelBox:        return "Fuel & Laps";
        case DashWidgetType::TyresFourBox:   return "4 Tyres (Temp/PSI)";
        case DashWidgetType::PedalsBar:      return "Pedals (Thr/Brk)";
        case DashWidgetType::LapTimesBox:    return "Lap Times (Cur/Best)";
        case DashWidgetType::ElectronicsBox: return "TC / ABS / Bias";
    }
    return "Widget";
}

bool DashTemplate::save_to_ini(const std::filesystem::path& path) const {
    IniConfig ini;
    ini.set("CANVAS", "name", name);
    ini.set("CANVAS", "width", std::to_string(static_cast<int>(canvas_w)));
    ini.set("CANVAS", "height", std::to_string(static_cast<int>(canvas_h)));
    ini.set("CANVAS", "count", std::to_string(widgets.size()));

    for (std::size_t i = 0; i < widgets.size(); ++i) {
        const auto& w = widgets[i];
        const std::string sec = "W_" + std::to_string(i);
        ini.set(sec, "id", std::to_string(w.id));
        ini.set(sec, "type", std::to_string(static_cast<int>(w.type)));
        ini.set(sec, "label", w.label);
        ini.set(sec, "x", std::to_string(static_cast<int>(w.x)));
        ini.set(sec, "y", std::to_string(static_cast<int>(w.y)));
        ini.set(sec, "w", std::to_string(static_cast<int>(w.w)));
        ini.set(sec, "h", std::to_string(static_cast<int>(w.h)));
        char fbuf[32];
        std::snprintf(fbuf, sizeof(fbuf), "%.2f", static_cast<double>(w.font_scale));
        ini.set(sec, "scale", fbuf);
        ini.set(sec, "color", std::to_string(w.accent_rgba));
    }
    return ini.save(path.string());
}

bool DashTemplate::load_from_ini(const std::filesystem::path& path) {
    IniConfig ini;
    if (!ini.load(path.string())) return false;

    name = ini.get("CANVAS", "name", path.stem().string());
    canvas_w = static_cast<float>(ini.get_int("CANVAS", "width", 800));
    canvas_h = static_cast<float>(ini.get_int("CANVAS", "height", 480));
    const int count = ini.get_int("CANVAS", "count", 0);

    widgets.clear();
    for (int i = 0; i < count; ++i) {
        const std::string sec = "W_" + std::to_string(i);
        if (!ini.has_section(sec)) continue;
        DashWidget w{};
        w.id = ini.get_int(sec, "id", i + 1);
        w.type = static_cast<DashWidgetType>(ini.get_int(sec, "type", 2));
        w.label = ini.get(sec, "label", "DATA");
        w.x = static_cast<float>(ini.get_int(sec, "x", 20));
        w.y = static_cast<float>(ini.get_int(sec, "y", 20));
        w.w = static_cast<float>(ini.get_int(sec, "w", 160));
        w.h = static_cast<float>(ini.get_int(sec, "h", 80));
        try { w.font_scale = std::stof(ini.get(sec, "scale", "1.30")); } catch (...) { w.font_scale = 1.30f; }
        try { w.accent_rgba = static_cast<uint32_t>(std::stoul(ini.get(sec, "color", "4281909240"))); }
        catch (...) { w.accent_rgba = 0xFF38BDF8; }
        widgets.push_back(std::move(w));
    }
    return true;
}

DashTemplate DashTemplate::make_default_gt3() {
    DashTemplate t{};
    t.name = "GT3_Pro";
    t.canvas_w = 800.0f;
    t.canvas_h = 460.0f;
    t.widgets = {
        {1, DashWidgetType::RpmLedBar,      "SHIFT LED",   20.0f,  15.0f, 760.0f,  46.0f, 1.0f, 0xFF22E55A},
        {2, DashWidgetType::GearBox,        "GEAR",       315.0f,  80.0f, 170.0f, 210.0f, 3.2f, 0xFF38BDF8},
        {3, DashWidgetType::SpeedBox,       "KM/H",        25.0f,  80.0f, 265.0f, 100.0f, 1.8f, 0xFFF8FAFC},
        {4, DashWidgetType::RpmBox,         "RPM",         25.0f, 190.0f, 265.0f, 100.0f, 1.6f, 0xFFFACC15},
        {5, DashWidgetType::TyresFourBox,   "TYRES IMO",  510.0f,  80.0f, 270.0f, 210.0f, 1.1f, 0xFF4ADE80},
        {6, DashWidgetType::ElectronicsBox, "TC/ABS/BB",   25.0f, 305.0f, 265.0f, 130.0f, 1.2f, 0xFFFB923C},
        {7, DashWidgetType::LapTimesBox,    "LAP TIMING", 315.0f, 305.0f, 260.0f, 130.0f, 1.1f, 0xFF38BDF8},
        {8, DashWidgetType::FuelBox,        "FUEL",       590.0f, 305.0f, 190.0f, 130.0f, 1.2f, 0xFFA78BFA}
    };
    return t;
}

DashTemplate DashTemplate::make_default_formula() {
    DashTemplate t{};
    t.name = "Formula_OLED";
    t.canvas_w = 800.0f;
    t.canvas_h = 460.0f;
    t.widgets = {
        {1, DashWidgetType::RpmLedBar,      "F1 LED",      20.0f,  15.0f, 760.0f,  52.0f, 1.0f, 0xFFEF4444},
        {2, DashWidgetType::GearBox,        "GEAR",       320.0f,  85.0f, 160.0f, 220.0f, 3.4f, 0xFF22D3EE},
        {3, DashWidgetType::SpeedBox,       "SPEED",       30.0f,  95.0f, 260.0f, 110.0f, 1.9f, 0xFFFFFFFF},
        {4, DashWidgetType::LapTimesBox,    "DELTA/LAP",  510.0f,  95.0f, 260.0f, 110.0f, 1.3f, 0xFF4ADE80},
        {5, DashWidgetType::PedalsBar,      "PEDALS",      30.0f, 225.0f, 260.0f,  80.0f, 1.0f, 0xFF38BDF8},
        {6, DashWidgetType::FuelBox,        "ERS / FUEL", 510.0f, 225.0f, 260.0f,  80.0f, 1.2f, 0xFFFACC15},
        {7, DashWidgetType::TyresFourBox,   "TYRES",       30.0f, 325.0f, 740.0f, 115.0f, 1.1f, 0xFF38BDF8}
    };
    return t;
}

} // namespace osw
