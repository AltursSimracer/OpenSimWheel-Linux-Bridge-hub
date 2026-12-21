#include "osw/wheel_tuner.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <vector>

#ifdef _WIN32
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <windows.h>
#include <dinput.h>
#else
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace osw {

namespace {
#ifndef _WIN32
inline bool test_bit(std::size_t bit, const unsigned long* array) {
    return (array[bit / (sizeof(long) * 8)] >> (bit % (sizeof(long) * 8))) & 1UL;
}
#else
struct WinDiContext {
    IDirectInput8W* di{nullptr};
    IDirectInputDevice8W* wheel{nullptr};
    IDirectInputDevice8W* pedals{nullptr};
    IDirectInputEffect* eff_soft_lock{nullptr};
    IDirectInputEffect* eff_idle_spring{nullptr};
    IDirectInputEffect* eff_ac_const{nullptr};
    IDirectInputEffect* eff_ac_damper{nullptr};
    IDirectInputEffect* eff_test{nullptr};
};

WinDiContext& di_ctx() noexcept {
    static WinDiContext ctx{};
    return ctx;
}

std::string wstring_to_utf8(const wchar_t* ws) {
    if (!ws || !ws[0]) return {};
    const int sz = ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, nullptr, 0, nullptr, nullptr);
    if (sz <= 1) return {};
    std::string out(static_cast<std::size_t>(sz - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, ws, -1, out.data(), sz, nullptr, nullptr);
    return out;
}

bool ensure_dinput_init() noexcept {
    auto& c = di_ctx();
    if (c.di) return true;
    return SUCCEEDED(::DirectInput8Create(::GetModuleHandleW(nullptr), DIRECTINPUT_VERSION,
                                          IID_IDirectInput8W, reinterpret_cast<void**>(&c.di), nullptr));
}

void release_di_effect(IDirectInputEffect*& eff) noexcept {
    if (eff) {
        eff->Stop();
        eff->Release();
        eff = nullptr;
    }
}

bool apply_di_constant_force(IDirectInputDevice8W* dev, IDirectInputEffect*& eff,
                             LONG force_signed, DWORD duration_ms) noexcept {
    if (!dev) return false;
    LONG mag = std::clamp<LONG>(force_signed, -10000, 10000);
    DWORD axes[1] = {DIJOFS_X};
    LONG dir[1] = {1};

    DICONSTANTFORCE cf{};
    cf.lMagnitude = mag;

    DIEFFECT de{};
    de.dwSize = sizeof(DIEFFECT);
    de.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
    de.dwDuration = (duration_ms == 0) ? INFINITE : (duration_ms * 1000);
    de.dwGain = DI_FFNOMINALMAX;
    de.dwTriggerButton = DIEB_NOTRIGGER;
    de.cAxes = 1;
    de.rgdwAxes = axes;
    de.rglDirection = dir;
    de.cbTypeSpecificParams = sizeof(DICONSTANTFORCE);
    de.lpvTypeSpecificParams = &cf;

    if (!eff) {
        if (FAILED(dev->CreateEffect(GUID_ConstantForce, &de, &eff, nullptr)) || !eff) {
            return false;
        }
        return SUCCEEDED(eff->Start(1, 0));
    }
    const DWORD flags = (duration_ms == 0)
        ? DIEP_TYPESPECIFICPARAMS
        : (DIEP_TYPESPECIFICPARAMS | DIEP_DURATION | DIEP_START);
    return SUCCEEDED(eff->SetParameters(&de, flags));
}
#endif
} // namespace

double WheelTuner::now_sec() noexcept {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

WheelTuner::~WheelTuner() {
    close_evdev();
}

void WheelTuner::rescan_devices() {
    close_evdev();
    evdev_name_ = "Nessun volante rilevato";
    pedals_name_ = "Nessuna pedaliera rilevata";
    ensure_evdev_open();
    ensure_pedals_open();
}

void WheelTuner::close_wheel_only() noexcept {
#ifdef _WIN32
    auto& c = di_ctx();
    release_di_effect(c.eff_soft_lock);
    release_di_effect(c.eff_idle_spring);
    release_di_effect(c.eff_ac_const);
    release_di_effect(c.eff_ac_damper);
    release_di_effect(c.eff_test);
    if (c.wheel) {
        c.wheel->Unacquire();
        c.wheel->Release();
        c.wheel = nullptr;
    }
    evdev_fd_ = -1;
    soft_lock_active_ = false;
    idle_spring_active_ = false;
    ac_running_ = false;
    ac_phase_ = 0;
#else
    if (evdev_fd_ >= 0) {
        auto rm_ff = [&](int& id) noexcept {
            if (id >= 0) {
                struct input_event stop{};
                stop.type = EV_FF; stop.code = static_cast<uint16_t>(id); stop.value = 0;
                (void)::write(evdev_fd_, &stop, sizeof(stop));
                ::ioctl(evdev_fd_, EVIOCRMFF, id);
                id = -1;
            }
        };
        rm_ff(ac_spring_id_); rm_ff(ac_damper_id_); rm_ff(soft_lock_id_);
        rm_ff(idle_spring_id_); rm_ff(test_pulse_id_);
        soft_lock_active_ = false; idle_spring_active_ = false;
        ac_running_ = false; ac_phase_ = 0;
        ::close(evdev_fd_); evdev_fd_ = -1;
    }
#endif
}

void WheelTuner::close_pedals_only() noexcept {
#ifdef _WIN32
    auto& c = di_ctx();
    if (c.pedals) {
        c.pedals->Unacquire();
        c.pedals->Release();
        c.pedals = nullptr;
    }
    pedals_fd_ = -1;
#else
    if (pedals_fd_ >= 0) { ::close(pedals_fd_); pedals_fd_ = -1; }
#endif
}

void WheelTuner::close_evdev() noexcept { close_wheel_only(); close_pedals_only(); }

void WheelTuner::load_from_config(const IniConfig& cfg) {
    hw_angle_deg         = std::clamp(cfg.get_int("WHEEL_TUNER", "hw_angle_deg", 540), 180, 2520);
    hw_torque_pct        = std::clamp(cfg.get_int("WHEEL_TUNER", "hw_torque_pct", 100), 10, 100);
    led_start_pct        = std::clamp(cfg.get_int("WHEEL_TUNER", "led_start_pct", 40), 10, 95);
    led_shift_pct        = std::clamp(cfg.get_int("WHEEL_TUNER", "led_shift_pct", 94), led_start_pct + 1, 100);
    soft_lock_enabled    = (cfg.get_int("WHEEL_TUNER", "soft_lock_enabled", 1) != 0);
    soft_lock_strength   = std::clamp(cfg.get_int("WHEEL_TUNER", "soft_lock_strength", 80), 0, 100);
    auto_center_on_start = (cfg.get_int("WHEEL_TUNER", "auto_center_on_start", 1) != 0);
    idle_spring_enabled  = (cfg.get_int("WHEEL_TUNER", "idle_spring_enabled", 0) != 0);
    idle_spring_strength = std::clamp(cfg.get_int("WHEEL_TUNER", "idle_spring_strength", 35), 0, 100);
    try { sw_offset_deg = std::clamp(std::stof(cfg.get("WHEEL_TUNER", "sw_offset_deg", "0.0")), -720.0f, 720.0f); }
    catch (...) { sw_offset_deg = 0.0f; }
    for (std::size_t i = 0; i < 3; ++i) {
        const std::string pfx = "pedal_" + std::to_string(i) + "_";
        pedals[i].cal_min = cfg.get_int("WHEEL_TUNER", pfx + "min", -1);
        pedals[i].cal_max = cfg.get_int("WHEEL_TUNER", pfx + "max", -1);
        try { pedals[i].dz_low  = std::clamp(std::stof(cfg.get("WHEEL_TUNER", pfx + "dz_low", "0.02")), 0.0f, 0.45f); } catch (...) { pedals[i].dz_low = 0.02f; }
        try { pedals[i].dz_high = std::clamp(std::stof(cfg.get("WHEEL_TUNER", pfx + "dz_high", "0.01")), 0.0f, 0.45f); } catch (...) { pedals[i].dz_high = 0.01f; }
        try { pedals[i].gamma   = std::clamp(std::stof(cfg.get("WHEEL_TUNER", pfx + "gamma", "1.00")), 0.40f, 3.00f); } catch (...) { pedals[i].gamma = 1.0f; }
    }
}

void WheelTuner::save_to_config(IniConfig& cfg, const std::string& cfg_path) const {
    cfg.set("WHEEL_TUNER", "hw_angle_deg", std::to_string(hw_angle_deg));
    cfg.set("WHEEL_TUNER", "hw_torque_pct", std::to_string(hw_torque_pct));
    cfg.set("WHEEL_TUNER", "led_start_pct", std::to_string(led_start_pct));
    cfg.set("WHEEL_TUNER", "led_shift_pct", std::to_string(led_shift_pct));
    cfg.set("WHEEL_TUNER", "soft_lock_enabled", soft_lock_enabled ? "1" : "0");
    cfg.set("WHEEL_TUNER", "soft_lock_strength", std::to_string(soft_lock_strength));
    cfg.set("WHEEL_TUNER", "auto_center_on_start", auto_center_on_start ? "1" : "0");
    cfg.set("WHEEL_TUNER", "idle_spring_enabled", idle_spring_enabled ? "1" : "0");
    cfg.set("WHEEL_TUNER", "idle_spring_strength", std::to_string(idle_spring_strength));

    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(sw_offset_deg));
    cfg.set("WHEEL_TUNER", "sw_offset_deg", buf);

    for (std::size_t i = 0; i < 3; ++i) {
        const std::string pfx = "pedal_" + std::to_string(i) + "_";
        cfg.set("WHEEL_TUNER", pfx + "min", std::to_string(pedals[i].cal_min));
        cfg.set("WHEEL_TUNER", pfx + "max", std::to_string(pedals[i].cal_max));
        std::snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(pedals[i].dz_low));
        cfg.set("WHEEL_TUNER", pfx + "dz_low", buf);
        std::snprintf(buf, sizeof(buf), "%.3f", static_cast<double>(pedals[i].dz_high));
        cfg.set("WHEEL_TUNER", pfx + "dz_high", buf);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(pedals[i].gamma));
        cfg.set("WHEEL_TUNER", pfx + "gamma", buf);
    }
    (void)cfg.save(cfg_path);
}
void WheelTuner::ensure_evdev_open() {
#ifdef _WIN32
    if (evdev_fd_ >= 0 && di_ctx().wheel != nullptr) return;
    if (!ensure_dinput_init()) return;

    struct EnumWheelCtx {
        GUID best_guid{};
        std::string best_name;
        bool found{false};
        bool found_ffb{false};
    } ectx{};

    di_ctx().di->EnumDevices(DI8DEVCLASS_GAMECTRL, [](LPCDIDEVICEINSTANCEW inst, LPVOID ref) -> BOOL {
        auto* ctx = static_cast<EnumWheelCtx*>(ref);
        const std::string name = wstring_to_utf8(inst->tszProductName);
        if (name.find("Pedal") != std::string::npos || name.find("pedal") != std::string::npos ||
            name.find("CB1") != std::string::npos) {
            return DIENUM_CONTINUE;
        }
        IDirectInputDevice8W* dev = nullptr;
        if (SUCCEEDED(di_ctx().di->CreateDevice(inst->guidInstance, &dev, nullptr)) && dev) {
            DIDEVCAPS caps{};
            caps.dwSize = sizeof(DIDEVCAPS);
            if (SUCCEEDED(dev->GetCapabilities(&caps))) {
                const bool has_ffb = (caps.dwFlags & DIDC_FORCEFEEDBACK) != 0;
                const bool is_wheel_type = ((inst->dwDevType & 0xFF) == DI8DEVTYPE_DRIVING) ||
                                           name.find("PXN") != std::string::npos ||
                                           name.find("Wheel") != std::string::npos ||
                                           name.find("VD10") != std::string::npos;
                if (has_ffb || is_wheel_type) {
                    if (!ctx->found || (has_ffb && !ctx->found_ffb)) {
                        ctx->best_guid = inst->guidInstance;
                        ctx->best_name = name.empty() ? "DirectInput Wheel Base" : name;
                        ctx->found = true;
                        ctx->found_ffb = has_ffb;
                    }
                }
            }
            dev->Release();
        }
        return ctx->found_ffb ? DIENUM_STOP : DIENUM_CONTINUE;
    }, &ectx, DIEDFL_ATTACHEDONLY);

    if (!ectx.found) return;

    IDirectInputDevice8W* dev = nullptr;
    if (FAILED(di_ctx().di->CreateDevice(ectx.best_guid, &dev, nullptr)) || !dev) return;
    if (FAILED(dev->SetDataFormat(&c_dfDIJoystick2))) { dev->Release(); return; }

    static HWND s_ffb_hwnd = nullptr;
    if (!s_ffb_hwnd) {
        s_ffb_hwnd = ::CreateWindowExW(0, L"STATIC", L"OSW_FFB_Host", 0, 0, 0, 0, 0,
                                       HWND_MESSAGE, nullptr, ::GetModuleHandleW(nullptr), nullptr);
    }
    HWND hwnd = s_ffb_hwnd ? s_ffb_hwnd : ::GetActiveWindow();
    if (FAILED(dev->SetCooperativeLevel(hwnd, DISCL_BACKGROUND | DISCL_EXCLUSIVE))) {
        (void)dev->SetCooperativeLevel(hwnd, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE);
    }

    DIPROPDWORD dip{};
    dip.diph.dwSize = sizeof(DIPROPDWORD);
    dip.diph.dwHeaderSize = sizeof(DIPROPHEADER);
    dip.diph.dwHow = DIPH_DEVICE;
    dip.dwData = FALSE;
    (void)dev->SetProperty(DIPROP_AUTOCENTER, &dip.diph);

    DIPROPRANGE range{};
    range.diph.dwSize = sizeof(DIPROPRANGE);
    range.diph.dwHeaderSize = sizeof(DIPROPHEADER);
    range.diph.dwObj = DIJOFS_X;
    range.diph.dwHow = DIPH_BYOFFSET;
    if (SUCCEEDED(dev->GetProperty(DIPROP_RANGE, &range.diph)) && range.lMax > range.lMin) {
        abs_min_ = static_cast<int>(range.lMin);
        abs_max_ = static_cast<int>(range.lMax);
    } else {
        abs_min_ = 0;
        abs_max_ = 65535;
    }

    (void)dev->Acquire();
    di_ctx().wheel = dev;
    evdev_fd_ = 1;
    evdev_name_ = ectx.best_name;
#else
    if (evdev_fd_ >= 0) return;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/dev/input/by-id", ec)) {
        const std::string fname = entry.path().filename().string();
        if (fname.find("event-joystick") == std::string::npos) continue;
        if (fname.find("CB1") != std::string::npos || fname.find("Pedals") != std::string::npos) continue;
        const int fd = ::open(entry.path().c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) {
            struct input_absinfo absx{};
            if (::ioctl(fd, EVIOCGABS(ABS_X), &absx) == 0 && absx.maximum > absx.minimum) {
                evdev_fd_ = fd;
                abs_min_ = absx.minimum;
                abs_max_ = absx.maximum;
                raw_x_ = absx.value;
                update_steer_norm_from_raw();
                char name[128] = "Wheel Base";
                (void)::ioctl(fd, EVIOCGNAME(sizeof(name)), name);
                evdev_name_ = name;
                return;
            }
            ::close(fd);
        }
    }
#endif
}

void WheelTuner::ensure_pedals_open() {
#ifdef _WIN32
    if (pedals_fd_ >= 0 && di_ctx().pedals != nullptr) return;
    if (!ensure_dinput_init()) return;

    struct EnumPedalsCtx {
        GUID guid{};
        std::string name;
        bool found{false};
    } pctx{};

    di_ctx().di->EnumDevices(DI8DEVCLASS_GAMECTRL, [](LPCDIDEVICEINSTANCEW inst, LPVOID ref) -> BOOL {
        auto* ctx = static_cast<EnumPedalsCtx*>(ref);
        const std::string name = wstring_to_utf8(inst->tszProductName);
        if (name.find("Pedal") != std::string::npos || name.find("pedal") != std::string::npos ||
            name.find("Heusinkveld") != std::string::npos || name.find("Fanatec") != std::string::npos ||
            name.find("Simjack") != std::string::npos || name.find("Simsonn") != std::string::npos) {
            ctx->guid = inst->guidInstance;
            ctx->name = name;
            ctx->found = true;
            return DIENUM_STOP;
        }
        return DIENUM_CONTINUE;
    }, &pctx, DIEDFL_ATTACHEDONLY);

    if (!pctx.found) return;

    IDirectInputDevice8W* dev = nullptr;
    if (FAILED(di_ctx().di->CreateDevice(pctx.guid, &dev, nullptr)) || !dev) return;
    if (FAILED(dev->SetDataFormat(&c_dfDIJoystick2))) { dev->Release(); return; }
    HWND hwnd = ::GetActiveWindow();
    if (!hwnd) hwnd = ::GetDesktopWindow();
    (void)dev->SetCooperativeLevel(hwnd, DISCL_BACKGROUND | DISCL_NONEXCLUSIVE);
    (void)dev->Acquire();

    di_ctx().pedals = dev;
    pedals_fd_ = 1;
    pedals_name_ = pctx.name;
    for (std::size_t i = 0; i < 3; ++i) {
        pedals[i].code = static_cast<int>(i);
        pedals[i].hw_min = 0;
        pedals[i].hw_max = 65535;
        if (pedals[i].cal_min < 0 || pedals[i].cal_min >= 65535) pedals[i].cal_min = 0;
        if (pedals[i].cal_max <= pedals[i].cal_min || pedals[i].cal_max > 65535) pedals[i].cal_max = 65535;
    }
#else
    if (pedals_fd_ >= 0) return;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/dev/input/by-id", ec)) {
        const std::string fname = entry.path().filename().string();
        if (fname.find("event") == std::string::npos) continue;
        if (fname.find("kbd") != std::string::npos || fname.find("mouse") != std::string::npos) continue;
        if (fname.find("CB1") != std::string::npos || fname.find("VD10") != std::string::npos) continue;
        if (fname.find("Pedal") == std::string::npos && fname.find("pedal") == std::string::npos &&
            fname.find("Heusinkveld") == std::string::npos && fname.find("Fanatec") == std::string::npos &&
            fname.find("Simjack") == std::string::npos && fname.find("Simsonn") == std::string::npos) {
            continue;
        }
        const int fd = ::open(entry.path().c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd >= 0) {
            unsigned long abs_bits[(ABS_MAX / (sizeof(long) * 8)) + 1]{};
            if (::ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs_bits)), abs_bits) >= 0) {
                std::vector<int> found_codes;
                const int candidates[] = {ABS_Z, ABS_RZ, ABS_Y, ABS_X, ABS_RX, ABS_RY, ABS_THROTTLE, ABS_BRAKE, ABS_GAS, ABS_MISC};
                for (int c : candidates) {
                    if (test_bit(static_cast<std::size_t>(c), abs_bits)) {
                        struct input_absinfo ai{};
                        if (::ioctl(fd, EVIOCGABS(static_cast<unsigned int>(c)), &ai) == 0 && ai.maximum > ai.minimum) {
                            if (std::find(found_codes.begin(), found_codes.end(), c) == found_codes.end()) found_codes.push_back(c);
                        }
                    }
                }
                if (!found_codes.empty()) {
                    pedals_fd_ = fd;
                    char name[128] = "Sim Pedals";
                    (void)::ioctl(fd, EVIOCGNAME(sizeof(name)), name);
                    pedals_name_ = name;
                    for (std::size_t i = 0; i < 3 && i < found_codes.size(); ++i) {
                        struct input_absinfo ai{};
                        ::ioctl(fd, EVIOCGABS(static_cast<unsigned int>(found_codes[i])), &ai);
                        pedals[i].code = found_codes[i];
                        pedals[i].hw_min = ai.minimum;
                        pedals[i].hw_max = ai.maximum;
                        pedals[i].raw = ai.value;
                        if (pedals[i].cal_min < ai.minimum || pedals[i].cal_min >= ai.maximum) pedals[i].cal_min = ai.minimum;
                        if (pedals[i].cal_max <= pedals[i].cal_min || pedals[i].cal_max > ai.maximum) pedals[i].cal_max = ai.maximum;
                    }
                    return;
                }
            }
            ::close(fd);
        }
    }
#endif
}
void WheelTuner::update_steer_norm_from_raw() noexcept {
    const double mid = 0.5 * (static_cast<double>(abs_min_) + static_cast<double>(abs_max_));
    const double half = std::max(1.0, 0.5 * (static_cast<double>(abs_max_) - static_cast<double>(abs_min_)));
    steer_norm_ = std::clamp(static_cast<float>((static_cast<double>(raw_x_) - mid) / half), -1.0f, 1.0f);
}

void WheelTuner::poll_evdev() {
#ifdef _WIN32
    ensure_evdev_open();
    auto* dev = di_ctx().wheel;
    if (evdev_fd_ < 0 || !dev) return;
    if (FAILED(dev->Poll())) {
        if (FAILED(dev->Acquire())) {
            close_wheel_only();
            evdev_name_ = "Nessun volante rilevato";
            return;
        }
        (void)dev->Poll();
    }
    DIJOYSTATE2 js{};
    if (SUCCEEDED(dev->GetDeviceState(sizeof(DIJOYSTATE2), &js))) {
        raw_x_ = static_cast<int>(js.lX);
        update_steer_norm_from_raw();
    }
#else
    ensure_evdev_open();
    if (evdev_fd_ < 0) return;
    struct input_event ev{};
    while (true) {
        const ssize_t n = ::read(evdev_fd_, &ev, sizeof(ev));
        if (n == static_cast<ssize_t>(sizeof(ev))) {
            if (ev.type == EV_ABS && ev.code == ABS_X) raw_x_ = ev.value;
        } else {
            if (n < 0 && (errno == ENODEV || errno == EIO)) { close_wheel_only(); evdev_name_ = "Nessun volante rilevato"; return; }
            break;
        }
    }
    update_steer_norm_from_raw();
#endif
}

void WheelTuner::poll_pedals() {
#ifdef _WIN32
    ensure_pedals_open();
    auto* dev = di_ctx().pedals;
    if (pedals_fd_ < 0 || !dev) return;
    if (FAILED(dev->Poll())) {
        if (FAILED(dev->Acquire())) {
            close_pedals_only();
            pedals_name_ = "Nessuna pedaliera rilevata";
            return;
        }
        (void)dev->Poll();
    }
    DIJOYSTATE2 js{};
    if (SUCCEEDED(dev->GetDeviceState(sizeof(DIJOYSTATE2), &js))) {
        pedals[0].raw = static_cast<int>(js.lY);
        pedals[1].raw = static_cast<int>(js.lZ);
        pedals[2].raw = static_cast<int>(js.lRz);
        for (std::size_t i = 0; i < 3; ++i) pedals[i].norm = pedals[i].compute_norm();
    }
#else
    ensure_pedals_open();
    if (pedals_fd_ < 0) return;
    struct input_event ev{};
    while (true) {
        const ssize_t n = ::read(pedals_fd_, &ev, sizeof(ev));
        if (n == static_cast<ssize_t>(sizeof(ev))) {
            if (ev.type == EV_ABS) {
                for (std::size_t i = 0; i < 3; ++i)
                    if (pedals[i].code == ev.code) pedals[i].raw = ev.value;
            }
        } else {
            if (n < 0 && (errno == ENODEV || errno == EIO)) { close_pedals_only(); pedals_name_ = "Nessuna pedaliera rilevata"; return; }
            break;
        }
    }
    for (std::size_t i = 0; i < 3; ++i) pedals[i].norm = pedals[i].compute_norm();
#endif
}

void WheelTuner::update_soft_lock(float cur_live_deg) {
#ifdef _WIN32
    auto* dev = di_ctx().wheel;
    if (evdev_fd_ < 0 || !dev || ac_running_) return;
    const int16_t level = soft_lock_enabled ? compute_soft_lock_level(cur_live_deg, hw_angle_deg, soft_lock_strength) : 0;
    if (level <= 0) {
        if (soft_lock_active_ && di_ctx().eff_soft_lock) {
            di_ctx().eff_soft_lock->Stop();
            soft_lock_active_ = false;
        }
        return;
    }
    const LONG signed_force = static_cast<LONG>((cur_live_deg > 0.0f ? 1.0f : -1.0f) * (static_cast<float>(level) / 32767.0f) * 10000.0f);
    if (apply_di_constant_force(dev, di_ctx().eff_soft_lock, signed_force, 500)) {
        soft_lock_active_ = true;
    }
#else
    if (evdev_fd_ < 0 || ac_running_) return;
    const int16_t level = soft_lock_enabled ? compute_soft_lock_level(cur_live_deg, hw_angle_deg, soft_lock_strength) : 0;
    if (level <= 0) {
        if (soft_lock_active_ && soft_lock_id_ >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(soft_lock_id_); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            soft_lock_active_ = false;
        }
        return;
    }
    struct ff_effect eff{};
    eff.id = static_cast<int16_t>(soft_lock_id_);
    eff.type = FF_CONSTANT;
    eff.direction = (cur_live_deg > 0.0f) ? 0xC000 : 0x4000;
    eff.replay.length = 500;
    eff.u.constant.level = level;
    if (::ioctl(evdev_fd_, EVIOCSFF, &eff) >= 0) {
        soft_lock_id_ = eff.id;
        struct input_event play{};
        play.type = EV_FF; play.code = static_cast<uint16_t>(soft_lock_id_); play.value = 1;
        (void)::write(evdev_fd_, &play, sizeof(play));
        soft_lock_active_ = true;
    }
#endif
}
void WheelTuner::pulse_ffb_test() {
#ifdef _WIN32
    ensure_evdev_open();
    auto* dev = di_ctx().wheel;
    if (evdev_fd_ < 0 || !dev) {
        status_msg_ = "[ERR] Base volante non rilevata su DirectInput8";
        return;
    }
    if (apply_di_constant_force(dev, di_ctx().eff_test, 3500, 220)) {
        status_msg_ = "[OK] Impulso FFB inviato (DirectInput8)!";
    } else {
        status_msg_ = "[ERR] Effetto FFB non supportato dal driver";
    }
#else
    ensure_evdev_open();
    if (evdev_fd_ < 0) {
        status_msg_ = "[ERR] Base volante non rilevata su evdev";
        return;
    }
    struct ff_effect eff{};
    eff.id = static_cast<int16_t>(test_pulse_id_);
    eff.type = FF_CONSTANT;
    eff.direction = 0x4000;
    eff.replay.length = 220;
    eff.u.constant.level = 11000;
    if (::ioctl(evdev_fd_, EVIOCSFF, &eff) >= 0) {
        test_pulse_id_ = eff.id;
        struct input_event play{};
        play.type = EV_FF;
        play.code = static_cast<uint16_t>(eff.id);
        play.value = 1;
        (void)::write(evdev_fd_, &play, sizeof(play));
        status_msg_ = "[OK] Impulso FFB inviato!";
    }
#endif
}

void WheelTuner::start_ffb_autocenter() {
#ifdef _WIN32
    ensure_evdev_open();
    auto* dev = di_ctx().wheel;
    if (evdev_fd_ < 0 || !dev) {
        status_msg_ = "[ERR] Base volante non rilevata su DirectInput8";
        return;
    }
    release_di_effect(di_ctx().eff_ac_const);
    release_di_effect(di_ctx().eff_ac_damper);

    DWORD axes[1] = {DIJOFS_X};
    LONG dir[1] = {1};

    // Damper hardware leggero (25%) + Spring hardware nativo (1000Hz nel firmware PXN: zero saltelli!)
    DICONDITION damp_cond{};
    damp_cond.lOffset = 0;
    damp_cond.lPositiveCoefficient = 2500;
    damp_cond.lNegativeCoefficient = 2500;
    damp_cond.dwPositiveSaturation = 3500;
    damp_cond.dwNegativeSaturation = 3500;
    damp_cond.lDeadBand = 0;

    DIEFFECT de_damp{};
    de_damp.dwSize = sizeof(DIEFFECT);
    de_damp.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
    de_damp.dwDuration = INFINITE;
    de_damp.dwGain = DI_FFNOMINALMAX;
    de_damp.dwTriggerButton = DIEB_NOTRIGGER;
    de_damp.cAxes = 1;
    de_damp.rgdwAxes = axes;
    de_damp.rglDirection = dir;
    de_damp.cbTypeSpecificParams = sizeof(DICONDITION);
    de_damp.lpvTypeSpecificParams = &damp_cond;
    if (SUCCEEDED(dev->CreateEffect(GUID_Damper, &de_damp, &di_ctx().eff_ac_damper, nullptr)) && di_ctx().eff_ac_damper) {
        (void)di_ctx().eff_ac_damper->Start(1, 0);
    }

    DICONDITION spr_cond{};
    spr_cond.lOffset = 0;
    spr_cond.lPositiveCoefficient = 3200;
    spr_cond.lNegativeCoefficient = 3200;
    spr_cond.dwPositiveSaturation = 1400;
    spr_cond.dwNegativeSaturation = 1400;
    spr_cond.lDeadBand = 30;

    DIEFFECT de_spr{};
    de_spr.dwSize = sizeof(DIEFFECT);
    de_spr.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
    de_spr.dwDuration = INFINITE;
    de_spr.dwGain = DI_FFNOMINALMAX;
    de_spr.dwTriggerButton = DIEB_NOTRIGGER;
    de_spr.cAxes = 1;
    de_spr.rgdwAxes = axes;
    de_spr.rglDirection = dir;
    de_spr.cbTypeSpecificParams = sizeof(DICONDITION);
    de_spr.lpvTypeSpecificParams = &spr_cond;
    if (SUCCEEDED(dev->CreateEffect(GUID_Spring, &de_spr, &di_ctx().eff_ac_const, nullptr)) && di_ctx().eff_ac_const) {
        (void)di_ctx().eff_ac_const->Start(1, 0);
    }

    const double now = now_sec();
    ac_running_ = true;
    ac_phase_ = 1;
    ac_start_ts_ = now;
    ac_prev_ts_ = now;
    ac_centered_since_ = 0.0;
    ac_vel_filt_ = 0.0f;
    ac_prev_deg_ = live_deg();
    status_msg_ = "[AUTO] Centratura hardware (Spring 1000Hz attivo)...";
#else
    ensure_evdev_open();
    if (evdev_fd_ < 0) {
        status_msg_ = "[ERR] Base volante non rilevata su evdev";
        return;
    }
    auto rm_eff = [&](int& id) {
        if (id >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(id); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            ::ioctl(evdev_fd_, EVIOCRMFF, id);
            id = -1;
        }
    };
    rm_eff(ac_spring_id_);
    rm_eff(ac_damper_id_);

    struct ff_effect damp{};
    damp.id = -1;
    damp.type = FF_DAMPER;
    damp.direction = 0x4000;
    damp.replay.length = 0;
    damp.u.condition[0].right_saturation = 0x7FFF;
    damp.u.condition[0].left_saturation  = 0x7FFF;
    damp.u.condition[0].right_coeff      = 0x6800;
    damp.u.condition[0].left_coeff       = 0x6800;
    if (::ioctl(evdev_fd_, EVIOCSFF, &damp) >= 0) {
        ac_damper_id_ = damp.id;
        struct input_event play{};
        play.type = EV_FF; play.code = static_cast<uint16_t>(ac_damper_id_); play.value = 1;
        (void)::write(evdev_fd_, &play, sizeof(play));
    }

    const double now = now_sec();
    ac_running_ = true;
    ac_phase_ = 1;
    ac_start_ts_ = now;
    ac_prev_ts_ = now;
    ac_centered_since_ = 0.0;
    ac_vel_filt_ = 0.0f;
    ac_prev_deg_ = live_deg();
    status_msg_ = "[AUTO] Centratura smorzata (Damper attivo)...";
#endif
}
void WheelTuner::update_ffb_autocenter(MultiProtocolRouter& router, IniConfig& cfg, const std::string& cfg_path) {
    if (!ac_running_ || evdev_fd_ < 0) return;
    const double now = now_sec();
    const double el = now - ac_start_ts_;
    const float cur_deg = live_deg();

#ifdef _WIN32
    auto* dev = di_ctx().wheel;
    if (!dev) return;
    if (ac_phase_ == 1) {
        const double dt = std::clamp(now - ac_prev_ts_, 0.005, 0.05);
        const float raw_vel = (cur_deg - ac_prev_deg_) / static_cast<float>(dt);
        ac_vel_filt_ = ac_vel_filt_ * 0.80f + raw_vel * 0.20f;
        ac_prev_deg_ = cur_deg;
        ac_prev_ts_ = now;

        const float abs_deg = std::abs(cur_deg);
        if (abs_deg <= 2.5f && std::abs(ac_vel_filt_) <= 12.0f) {
            if (ac_centered_since_ <= 0.0) ac_centered_since_ = now;
        } else {
            ac_centered_since_ = 0.0;
        }

        const bool settled = (ac_centered_since_ > 0.0 && (now - ac_centered_since_) >= 0.40);
        if (settled || el >= 4.5) {
            release_di_effect(di_ctx().eff_ac_const);
            release_di_effect(di_ctx().eff_ac_damper);
            ac_phase_ = 2;
            ac_start_ts_ = now;
            return;
        }
    } else if (ac_phase_ == 2 && el >= 0.15) {
        (void)router.write_pxn_hardware_center();
        sw_offset_deg = 0.0f;
        save_to_config(cfg, cfg_path);
        ac_running_ = false;
        ac_phase_ = 0;
        status_msg_ = "[OK] Auto-centratura completata e Zero 0.0° salvato!";
    }
#else
    auto rm_eff = [&](int& id) {
        if (id >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(id); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            ::ioctl(evdev_fd_, EVIOCRMFF, id);
            id = -1;
        }
    };

    if (ac_phase_ == 1) {
        const double dt = std::clamp(now - ac_prev_ts_, 0.005, 0.05);
        const float raw_vel = (cur_deg - ac_prev_deg_) / static_cast<float>(dt);
        ac_vel_filt_ = ac_vel_filt_ * 0.80f + raw_vel * 0.20f;
        ac_prev_deg_ = cur_deg;
        ac_prev_ts_ = now;

        const float abs_deg = std::abs(cur_deg);
        if (abs_deg <= 2.5f && std::abs(ac_vel_filt_) <= 12.0f) {
            if (ac_centered_since_ <= 0.0) ac_centered_since_ = now;
        } else {
            ac_centered_since_ = 0.0;
        }

        const bool settled = (ac_centered_since_ > 0.0 && (now - ac_centered_since_) >= 0.35);
        if (settled || el >= 5.5) {
            rm_eff(ac_spring_id_);
            rm_eff(ac_damper_id_);
            ac_phase_ = 2;
            ac_start_ts_ = now;
            return;
        }

        float cmd = 0.0f;
        if (abs_deg > 2.0f) {
            const float ramp = std::clamp(static_cast<float>(el) / 0.8f, 0.1f, 1.0f);
            const float pull = std::clamp(cur_deg / 60.0f, -1.0f, 1.0f) * 0.15f;
            const float brake = std::clamp(ac_vel_filt_ / 90.0f, -1.0f, 1.0f) * 0.14f;
            cmd = std::clamp((pull + brake) * ramp, -0.18f, 0.18f);
        }

        struct ff_effect eff{};
        eff.id = static_cast<int16_t>(ac_spring_id_);
        eff.type = FF_CONSTANT;
        eff.direction = 0x4000;
        eff.replay.length = 0;
        eff.u.constant.level = static_cast<int16_t>(std::clamp(cmd * 32767.0f, -32767.0f, 32767.0f));

        if (::ioctl(evdev_fd_, EVIOCSFF, &eff) >= 0) {
            const bool first_start = (ac_spring_id_ < 0);
            ac_spring_id_ = eff.id;
            if (first_start) {
                struct input_event play{};
                play.type = EV_FF; play.code = static_cast<uint16_t>(ac_spring_id_); play.value = 1;
                (void)::write(evdev_fd_, &play, sizeof(play));
            }
        }
    } else if (ac_phase_ == 2 && el >= 0.15) {
        (void)router.write_pxn_hardware_center();
        sw_offset_deg = 0.0f;
        save_to_config(cfg, cfg_path);
        ac_running_ = false;
        ac_phase_ = 0;
        status_msg_ = "[OK] Auto-centratura completata e Zero 0.0° salvato!";
    }
#endif
}

void WheelTuner::update_idle_spring(float cur_live_deg) {
#ifdef _WIN32
    auto* dev = di_ctx().wheel;
    if (evdev_fd_ < 0 || !dev || ac_running_) return;
    if (!idle_spring_enabled || std::abs(cur_live_deg) <= 1.0f) {
        if (idle_spring_active_ && di_ctx().eff_idle_spring) {
            di_ctx().eff_idle_spring->Stop();
            idle_spring_active_ = false;
        }
        return;
    }
    const float half_ang = std::max(90.0f, static_cast<float>(hw_angle_deg) * 0.5f);
    const float ratio = std::clamp(std::abs(cur_live_deg) / (half_ang * 0.35f), 0.08f, 1.0f);
    const LONG mag = static_cast<LONG>((cur_live_deg > 0.0f ? 1.0f : -1.0f) * ratio * (static_cast<float>(idle_spring_strength) / 100.0f) * 8500.0f);
    if (apply_di_constant_force(dev, di_ctx().eff_idle_spring, mag, 500)) {
        idle_spring_active_ = true;
    }
#else
    if (evdev_fd_ < 0 || ac_running_) return;
    if (!idle_spring_enabled || std::abs(cur_live_deg) <= 1.0f) {
        if (idle_spring_active_ && idle_spring_id_ >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(idle_spring_id_); stop.value = 0;
            (void)::write(evdev_fd_, &stop, sizeof(stop));
            idle_spring_active_ = false;
        }
        return;
    }

    const float half_ang = std::max(90.0f, static_cast<float>(hw_angle_deg) * 0.5f);
    const float ratio = std::clamp(std::abs(cur_live_deg) / (half_ang * 0.35f), 0.08f, 1.0f);
    const int mag = static_cast<int>(ratio * (static_cast<float>(idle_spring_strength) / 100.0f) * 28000.0f);

    struct ff_effect eff{};
    eff.id = static_cast<int16_t>(idle_spring_id_);
    eff.type = FF_CONSTANT;
    eff.direction = (cur_live_deg > 0.0f) ? 0xC000 : 0x4000;
    eff.replay.length = 500;
    eff.u.constant.level = static_cast<int16_t>(std::clamp(mag, 0, 32767));

    if (::ioctl(evdev_fd_, EVIOCSFF, &eff) >= 0) {
        idle_spring_id_ = eff.id;
        struct input_event play{};
        play.type = EV_FF; play.code = static_cast<uint16_t>(idle_spring_id_); play.value = 1;
        (void)::write(evdev_fd_, &play, sizeof(play));
        idle_spring_active_ = true;
    }
#endif
}

void WheelTuner::tick(MultiProtocolRouter& router, IniConfig& cfg, const std::string& cfg_path) {
    poll_evdev();
    poll_pedals();
    if (evdev_fd_ >= 0 && auto_center_on_start && !startup_ac_done_ && !ac_running_) {
        startup_ac_done_ = true;
        start_ffb_autocenter();
    }
    update_ffb_autocenter(router, cfg, cfg_path);
    const float d = live_deg();
    update_soft_lock(d);
    update_idle_spring(d);
}

} // namespace osw