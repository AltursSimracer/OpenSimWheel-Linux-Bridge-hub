#include "osw/output_router.hpp"
#include "osw/ini_config.hpp"
#include "osw/net_scanner.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <hidsdi.h>
#include <setupapi.h>
#else
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/hidraw.h>
#include <linux/joystick.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#include <signal.h>
#endif

namespace osw {

namespace {
constexpr const char* PXN_LED_LOCK_PATH = "/tmp/osw_pxn_led.lock";

[[nodiscard]] bool is_led_studio_lock_active() noexcept {
#ifdef _WIN32
    HANDLE hMutex = ::OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\OSW_PXN_LED_STUDIO_LOCK");
    if (hMutex != nullptr) {
        ::CloseHandle(hMutex);
        return true;
    }
    return false;
#else
    std::ifstream ifs{PXN_LED_LOCK_PATH};
    if (!ifs.is_open()) return false;
    pid_t pid = 0;
    ifs >> pid;
    if (pid <= 0) return false;
    if (::kill(pid, 0) == 0 || errno == EPERM) return true;
    std::error_code ec;
    std::filesystem::remove(PXN_LED_LOCK_PATH, ec);
    return false;
#endif
}

void write_led_studio_lock(bool active) noexcept {
#ifdef _WIN32
    static HANDLE s_lock_mutex = nullptr;
    if (active) {
        if (s_lock_mutex == nullptr)
            s_lock_mutex = ::CreateMutexW(nullptr, TRUE, L"Local\\OSW_PXN_LED_STUDIO_LOCK");
    } else if (s_lock_mutex != nullptr) {
        ::CloseHandle(s_lock_mutex);
        s_lock_mutex = nullptr;
    }
#else
    if (active) {
        std::ofstream ofs{PXN_LED_LOCK_PATH, std::ios::trunc};
        if (ofs.is_open()) ofs << ::getpid() << "\n";
    } else {
        std::error_code ec;
        std::filesystem::remove(PXN_LED_LOCK_PATH, ec);
    }
#endif
}

bool write_raw_device(SerialHandle h, const uint8_t* data, std::size_t len, bool is_hid = true) noexcept {
    if (h == INVALID_SERIAL || data == nullptr || len == 0) return false;
#ifdef _WIN32
    if (is_hid) {
        PHIDP_PREPARSED_DATA preparsed = nullptr;
        HIDP_CAPS caps{};
        std::size_t target_len = len;
        if (::HidD_GetPreparsedData(h, &preparsed)) {
            if (::HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS && caps.OutputReportByteLength > 0)
                target_len = caps.OutputReportByteLength;
            ::HidD_FreePreparsedData(preparsed);
        }
        std::array<uint8_t, 128> buf{};
        const std::size_t copy_len = std::min({len, target_len, buf.size()});
        std::memcpy(buf.data(), data, copy_len);
        DWORD written = 0;
        const DWORD to_write = static_cast<DWORD>(std::min(target_len, buf.size()));
        if (!::WriteFile(h, buf.data(), to_write, &written, nullptr))
            return ::HidD_SetOutputReport(h, buf.data(), to_write) != FALSE;
        return true;
    } else {
        DWORD written = 0;
        return ::WriteFile(h, data, static_cast<DWORD>(len), &written, nullptr) != FALSE;
    }
#else
    (void)is_hid;
    const ssize_t r = ::write(h, data, len);
    return (r >= 0 || errno == EAGAIN);
#endif
}

#ifdef _WIN32
struct WinHidMatch {
    std::wstring path;
    USHORT vid{0};
    USHORT pid{0};
    USHORT usage_page{0};
    USHORT usage{0};
    USHORT out_report_len{0};
    std::wstring product;
};

HANDLE open_win_hid_path(const std::wstring& path) noexcept {
    HANDLE h = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        h = ::CreateFileW(path.c_str(), GENERIC_WRITE,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    }
    return h;
}

std::vector<WinHidMatch> enumerate_win_hid_devices() {
    std::vector<WinHidMatch> results;
    GUID hid_guid{};
    ::HidD_GetHidGuid(&hid_guid);
    HDEVINFO dev_info = ::SetupDiGetClassDevsW(&hid_guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (dev_info == INVALID_HANDLE_VALUE) return results;

    SP_DEVICE_INTERFACE_DATA if_data{};
    if_data.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA);

    for (DWORD idx = 0; ::SetupDiEnumDeviceInterfaces(dev_info, nullptr, &hid_guid, idx, &if_data); ++idx) {
        DWORD req_size = 0;
        ::SetupDiGetDeviceInterfaceDetailW(dev_info, &if_data, nullptr, 0, &req_size, nullptr);
        if (req_size == 0) continue;

        std::vector<uint8_t> detail_buf(req_size);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(detail_buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!::SetupDiGetDeviceInterfaceDetailW(dev_info, &if_data, detail, req_size, nullptr, nullptr)) continue;

        HANDLE h = open_win_hid_path(detail->DevicePath);
        if (h == INVALID_HANDLE_VALUE) continue;

        HIDD_ATTRIBUTES attr{};
        attr.Size = sizeof(HIDD_ATTRIBUTES);
        if (::HidD_GetAttributes(h, &attr)) {
            WinHidMatch m{};
            m.path = detail->DevicePath;
            m.vid = attr.VendorID;
            m.pid = attr.ProductID;
            PHIDP_PREPARSED_DATA preparsed = nullptr;
            if (::HidD_GetPreparsedData(h, &preparsed)) {
                HIDP_CAPS caps{};
                if (::HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS) {
                    m.usage_page = caps.UsagePage;
                    m.usage = caps.Usage;
                    m.out_report_len = caps.OutputReportByteLength;
                }
                ::HidD_FreePreparsedData(preparsed);
            }
            wchar_t prod_buf[128]{};
            if (::HidD_GetProductString(h, prod_buf, sizeof(prod_buf))) m.product = prod_buf;
            results.push_back(std::move(m));
        }
        ::CloseHandle(h);
    }
    ::SetupDiDestroyDeviceInfoList(dev_info);
    return results;
}
#endif
} // namespace
void MultiProtocolRouter::set_led_studio_mode(bool active) noexcept {
    is_led_studio_ = active;
    write_led_studio_lock(active);
}

MultiProtocolRouter::~MultiProtocolRouter() {
    if (is_led_studio_) write_led_studio_lock(false);
    close_serial();
    clear_pxn_gt_one_leds();
    if (pxn_ctrl_fd_ != INVALID_SERIAL) {
        std::array<uint8_t, 63> off_simhub{};
        off_simhub[0] = 0x01; off_simhub[1] = 0x13; off_simhub[2] = 0x04;
        off_simhub[3] = 0x01; off_simhub[4] = 0x01; off_simhub[5] = 0x01; off_simhub[6] = 0x00;
        (void)write_raw_device(pxn_ctrl_fd_, off_simhub.data(), off_simhub.size(), true);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    close_pxn_hid();
    close_wheel_hid();
}

void MultiProtocolRouter::close_wheel_hid() {
    if (wheel_hid_fd_ != INVALID_SERIAL) {
#ifdef _WIN32
        ::CloseHandle(wheel_hid_fd_);
#else
        ::close(wheel_hid_fd_);
#endif
        wheel_hid_fd_ = INVALID_SERIAL;
    }
    wheel_brand_ = WheelBrand::NONE;
}

SerialHandle MultiProtocolRouter::get_wheel_hid_fd() {
    if (wheel_hid_fd_ != INVALID_SERIAL) return wheel_hid_fd_;
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration<double>(now - wheel_last_try_).count() < 3.0) return INVALID_SERIAL;
    wheel_last_try_ = now;

#ifdef _WIN32
    for (const auto& dev : enumerate_win_hid_devices()) {
        if (dev.out_report_len == 0) continue;
        WheelBrand detected = WheelBrand::NONE;
        const char* brand_name = "";

        if (dev.vid == 0x046D &&
            (dev.pid == 0xC24F || dev.pid == 0xC260 || dev.pid == 0xC262 ||
             dev.pid == 0xC266 || dev.pid == 0xC26E || dev.pid == 0xC268)) {
            detected = WheelBrand::LOGITECH; brand_name = "Logitech G-Series";
        } else if (dev.vid == 0x0EB7) {
            detected = WheelBrand::FANATEC; brand_name = "Fanatec CSL/ClubSport/Podium";
        } else if (dev.vid == 0x346E) {
            detected = WheelBrand::MOZA; brand_name = "Moza Racing";
        } else if (dev.vid == 0x3670 || (dev.vid == 0x0483 && dev.product.find(L"Simagic") != std::wstring::npos)) {
            detected = WheelBrand::SIMAGIC; brand_name = "Simagic";
        }

        if (detected != WheelBrand::NONE) {
            HANDLE h = open_win_hid_path(dev.path);
            if (h != INVALID_HANDLE_VALUE) {
                wheel_hid_fd_ = h;
                wheel_brand_ = detected;
                std::printf("[MULTI-WHEEL HID] %s connesso (VID:%04X PID:%04X)\n", brand_name, dev.vid, dev.pid);
                return wheel_hid_fd_;
            }
        }
    }
#else
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/sys/class/hidraw", ec)) {
        const std::string hname = entry.path().filename().string();
        std::ifstream uev(entry.path() / "device" / "uevent");
        if (!uev.is_open()) continue;
        std::string txt((std::istreambuf_iterator<char>(uev)), std::istreambuf_iterator<char>());
        std::ranges::transform(txt, txt.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

        WheelBrand detected = WheelBrand::NONE;
        const char* brand_name = "";
        if (txt.find("046D") != std::string::npos &&
            (txt.find("C24F") != std::string::npos || txt.find("C260") != std::string::npos ||
             txt.find("C262") != std::string::npos || txt.find("C266") != std::string::npos ||
             txt.find("C26E") != std::string::npos || txt.find("C268") != std::string::npos)) {
            detected = WheelBrand::LOGITECH; brand_name = "Logitech G-Series";
        } else if (txt.find("0EB7") != std::string::npos) {
            detected = WheelBrand::FANATEC; brand_name = "Fanatec CSL/ClubSport/Podium";
        } else if (txt.find("346E") != std::string::npos) {
            detected = WheelBrand::MOZA; brand_name = "Moza Racing";
        } else if (txt.find("3670") != std::string::npos ||
                   (txt.find("0483") != std::string::npos && txt.find("SIMAGIC") != std::string::npos)) {
            detected = WheelBrand::SIMAGIC; brand_name = "Simagic";
        }

        if (detected != WheelBrand::NONE) {
            const std::string dev_path = "/dev/" + hname;
            const int fd = ::open(dev_path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
            if (fd >= 0) {
                wheel_hid_fd_ = fd;
                wheel_brand_ = detected;
                std::printf("[MULTI-WHEEL HID] %s connesso su %s\n", brand_name, dev_path.c_str());
                return wheel_hid_fd_;
            }
        }
    }
#endif
    return INVALID_SERIAL;
}

void MultiProtocolRouter::send_multi_wheel_leds(const DashState& dash_state) {
    const SerialHandle h = get_wheel_hid_fd();
    if (h == INVALID_SERIAL || wheel_brand_ == WheelBrand::NONE) return;

    const double pct = (dash_state.led_pct > 0)
        ? (std::clamp(dash_state.led_pct, 0, 100) / 100.0)
        : (dash_state.max_rpm > 0 ? std::clamp(static_cast<double>(dash_state.rpm) / dash_state.max_rpm, 0.0, 1.0) : 0.0);

    if (wheel_brand_ == WheelBrand::LOGITECH) {
        const int pairs = static_cast<int>(std::round(pct * 5.0));
        const uint8_t mask = (pairs > 0) ? static_cast<uint8_t>((1 << pairs) - 1) : 0x00;
        std::array<uint8_t, 8> rep{0x00, 0xF8, 0x12, mask, 0x00, 0x00, 0x00, 0x00};
        if (!write_raw_device(h, rep.data(), rep.size(), true)) close_wheel_hid();
    } else if (wheel_brand_ == WheelBrand::FANATEC) {
        const int leds_on = static_cast<int>(std::round(pct * 9.0));
        const uint16_t led_mask = (leds_on > 0) ? static_cast<uint16_t>((1 << leds_on) - 1) : 0;
        std::array<uint8_t, 8> rep{0x01, 0xF8, 0x09,
            static_cast<uint8_t>(led_mask & 0xFF),
            static_cast<uint8_t>((led_mask >> 8) & 0x01), 0x00, 0x00, 0x00};
        if (!write_raw_device(h, rep.data(), rep.size(), true)) close_wheel_hid();
    } else if (wheel_brand_ == WheelBrand::MOZA || wheel_brand_ == WheelBrand::SIMAGIC) {
        const int leds_on = static_cast<int>(std::round(pct * 10.0));
        const uint16_t led_mask = (leds_on > 0) ? static_cast<uint16_t>((1 << leds_on) - 1) : 0;
        std::array<uint8_t, 16> rep{};
        rep[0] = 0x01; rep[1] = 0x10;
        rep[2] = static_cast<uint8_t>(led_mask & 0xFF);
        rep[3] = static_cast<uint8_t>((led_mask >> 8) & 0x03);
        if (!write_raw_device(h, rep.data(), rep.size(), true)) close_wheel_hid();
    }
}

void MultiProtocolRouter::configure(bool enable_f1, bool enable_json, uint16_t json_port,
                                    std::string_view serial_port, int serial_baud,
                                    bool enable_usb_hid, bool enable_serial) {
    enable_f1_udp_ = enable_f1;
    enable_open_json_udp_ = enable_json;
    open_json_port_ = json_port;
    serial_port_.assign(serial_port);
    serial_baud_ = serial_baud;
    enable_usb_hid_ = enable_usb_hid;
    enable_serial_ = enable_serial;
    if (enable_usb_hid_) {
        (void)get_pxn_hid_fd();
        (void)get_wheel_hid_fd();
        DashState init_st{};
        maintain_wheel_link(init_st, false);
    }
    if (enable_serial_ && !serial_port_.empty()) get_serial_fd();
}

void MultiProtocolRouter::close_serial() {
    if (serial_fd_ != INVALID_SERIAL) {
#ifdef _WIN32
        ::CloseHandle(serial_fd_);
#else
        ::close(serial_fd_);
#endif
        serial_fd_ = INVALID_SERIAL;
    }
}

void MultiProtocolRouter::close_pxn_hid() {
    if (pxn_hid_fd_ != INVALID_SERIAL) {
#ifdef _WIN32
        ::CloseHandle(pxn_hid_fd_);
#else
        ::close(pxn_hid_fd_);
#endif
        pxn_hid_fd_ = INVALID_SERIAL;
    }
    if (pxn_ctrl_fd_ != INVALID_SERIAL) {
#ifdef _WIN32
        ::CloseHandle(pxn_ctrl_fd_);
#else
        ::close(pxn_ctrl_fd_);
#endif
        pxn_ctrl_fd_ = INVALID_SERIAL;
    }
}
SerialHandle MultiProtocolRouter::get_pxn_hid_fd() {
    if (!is_led_studio_ && is_led_studio_lock_active()) return INVALID_SERIAL;
    if (pxn_hid_fd_ != INVALID_SERIAL && pxn_ctrl_fd_ != INVALID_SERIAL) return pxn_hid_fd_;
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration<double>(now - pxn_last_try_).count() < 1.0) return pxn_hid_fd_;
    pxn_last_try_ = now;

#ifdef _WIN32
    std::wstring path_led_if00;
    std::wstring path_ctrl_if02;

    for (const auto& dev : enumerate_win_hid_devices()) {
        const bool is_pxn = (dev.vid == 0x36E6 || dev.vid == 0x11FF ||
                             dev.product.find(L"PXN") != std::wstring::npos);
        if (!is_pxn) continue;
        if (dev.pid == 0x8001 || dev.product.find(L"CB1") != std::wstring::npos) continue;
        if (dev.out_report_len == 0) continue;

        if (dev.usage_page >= 0xFF00 && dev.out_report_len <= 64) {
            if (path_ctrl_if02.empty()) path_ctrl_if02 = dev.path;
            else if (path_led_if00.empty()) path_led_if00 = dev.path;
        } else {
            if (path_led_if00.empty()) path_led_if00 = dev.path;
        }
    }
    if (path_led_if00.empty() && !path_ctrl_if02.empty()) path_led_if00 = path_ctrl_if02;

    if (pxn_ctrl_fd_ == INVALID_SERIAL && !path_ctrl_if02.empty()) {
        HANDLE cfd = open_win_hid_path(path_ctrl_if02);
        if (cfd != INVALID_HANDLE_VALUE) {
            pxn_ctrl_fd_ = cfd;
            std::array<uint8_t, 63> on_simhub{};
            on_simhub[0] = 0x01; on_simhub[1] = 0x13; on_simhub[2] = 0x04;
            on_simhub[3] = 0x01; on_simhub[4] = 0x01; on_simhub[5] = 0x01; on_simhub[6] = 0x01;
            (void)write_raw_device(pxn_ctrl_fd_, on_simhub.data(), on_simhub.size(), true);
            std::printf("[PXN BASE] Canale SimHub agganciato su Windows HID\n");
        }
    }

    if (pxn_hid_fd_ == INVALID_SERIAL && !path_led_if00.empty()) {
        HANDLE lfd = open_win_hid_path(path_led_if00);
        if (lfd != INVALID_HANDLE_VALUE) {
            pxn_hid_fd_ = lfd;
            std::array<std::array<uint8_t, 64>, 3> unlock{};
            unlock[0][0] = 0xD2; unlock[0][1] = 0x01;
            unlock[1][0] = 0xD2; unlock[1][1] = 0x02; unlock[1][2] = 0x01;
            unlock[2][0] = 0xD0; unlock[2][1] = 0x03;
            for (const auto& u : unlock) {
                (void)write_raw_device(pxn_hid_fd_, u.data(), u.size(), true);
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            pxn_keepalive_ts_ = {};
            std::printf("[PXN WHEEL] Canale LED 0xD1 agganciato e sbloccato su Windows HID\n");
        }
    }
#else
    std::string dev_led_if00;
    std::string dev_ctrl_if02;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/sys/class/hidraw", ec)) {
        const std::string hname = entry.path().filename().string();
        std::ifstream uev(entry.path() / "device" / "uevent");
        if (!uev.is_open()) continue;
        std::string txt((std::istreambuf_iterator<char>(uev)), std::istreambuf_iterator<char>());
        std::ranges::transform(txt, txt.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

        const bool is_pxn = (txt.find("36E6") != std::string::npos || txt.find("11FF") != std::string::npos || txt.find("PXN") != std::string::npos);
        if (!is_pxn) continue;
        if (txt.find("CB1") != std::string::npos || txt.find("8001") != std::string::npos) continue;

        std::ifstream rdf(entry.path() / "device" / "report_descriptor", std::ios::binary);
        if (!rdf.is_open()) continue;
        std::vector<uint8_t> rd((std::istreambuf_iterator<char>(rdf)), std::istreambuf_iterator<char>());
        if (rd.size() >= 16 && rd.size() <= 64 && rd[0] == 0x06 && rd[1] == 0x00 && rd[2] == 0xFF) dev_ctrl_if02 = "/dev/" + hname;
        else if (rd.size() > 200) dev_led_if00 = "/dev/" + hname;
    }

    if (pxn_ctrl_fd_ == INVALID_SERIAL && !dev_ctrl_if02.empty()) {
        const int cfd = ::open(dev_ctrl_if02.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (cfd >= 0) {
            pxn_ctrl_fd_ = cfd;
            std::array<uint8_t, 63> on_simhub{};
            on_simhub[0] = 0x01; on_simhub[1] = 0x13; on_simhub[2] = 0x04;
            on_simhub[3] = 0x01; on_simhub[4] = 0x01; on_simhub[5] = 0x01; on_simhub[6] = 0x01;
            ::write(pxn_ctrl_fd_, on_simhub.data(), on_simhub.size());
        }
    }
    if (pxn_hid_fd_ == INVALID_SERIAL && !dev_led_if00.empty()) {
        const int lfd = ::open(dev_led_if00.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
        if (lfd >= 0) {
            pxn_hid_fd_ = lfd;
            std::array<std::array<uint8_t, 64>, 3> unlock{};
            unlock[0][0] = 0xD2; unlock[0][1] = 0x01;
            unlock[1][0] = 0xD2; unlock[1][1] = 0x02; unlock[1][2] = 0x01;
            unlock[2][0] = 0xD0; unlock[2][1] = 0x03;
            for (const auto& u : unlock) {
                ::write(pxn_hid_fd_, u.data(), u.size());
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            pxn_keepalive_ts_ = {};
        }
    }
#endif
    return pxn_hid_fd_;
}

void MultiProtocolRouter::maintain_wheel_link(const DashState& dash_state, bool game_running) {
    if (!enable_usb_hid_) return;
    if (!is_led_studio_ && is_led_studio_lock_active()) {
        close_pxn_hid();
        close_wheel_hid();
        return;
    }
    (void)get_pxn_hid_fd();
    (void)get_wheel_hid_fd();

    const auto now = std::chrono::steady_clock::now();
    const double interval = game_running ? 0.25 : 0.75;
    if (pxn_ctrl_fd_ != INVALID_SERIAL &&
        (pxn_keepalive_ts_.time_since_epoch().count() == 0 ||
         std::chrono::duration<double>(now - pxn_keepalive_ts_).count() >= interval)) {
        pxn_keepalive_ts_ = now;
        std::array<uint8_t, 63> ka{};
        ka[0] = 0x01; ka[1] = 0x81; ka[2] = 0x02;
        if (!write_raw_device(pxn_ctrl_fd_, ka.data(), ka.size(), true)) {
            close_pxn_hid();
            return;
        }
    }

    if (!game_running) {
        send_pxn_gt_one_leds(dash_state);
        send_multi_wheel_leds(dash_state);
    }
}
bool MultiProtocolRouter::write_pxn_hardware_center() {
    const SerialHandle h = get_pxn_hid_fd();
    if (h == INVALID_SERIAL && pxn_ctrl_fd_ == INVALID_SERIAL) return false;
    std::array<uint8_t, 64> p1{};
    p1[0] = 0x23; p1[1] = 0x06; p1[2] = 0x01; p1[3] = 0x02; p1[4] = 0x01;
    std::array<uint8_t, 64> p2{};
    p2[0] = 0xFD; p2[1] = 0x02;
    bool ok1 = (h != INVALID_SERIAL) && write_raw_device(h, p1.data(), p1.size(), true);
    bool ok2 = (pxn_ctrl_fd_ != INVALID_SERIAL) && write_raw_device(pxn_ctrl_fd_, p1.data(), p1.size(), true);
    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    if (h != INVALID_SERIAL) ok1 = write_raw_device(h, p2.data(), p2.size(), true) || ok1;
    if (pxn_ctrl_fd_ != INVALID_SERIAL) ok2 = write_raw_device(pxn_ctrl_fd_, p2.data(), p2.size(), true) || ok2;
    return ok1 || ok2;
}

bool MultiProtocolRouter::write_pxn_hardware_angle(int degrees, int torque_pct) {
    const SerialHandle h = get_pxn_hid_fd();
    if (h == INVALID_SERIAL) return false;
    const int deg = std::clamp(degrees, 180, 1440);
    const uint8_t trq = static_cast<uint8_t>(std::clamp(torque_pct, 10, 100));
    std::array<uint8_t, 64> pkt{};
    pkt[0] = 0x41; pkt[1] = 0xE0; pkt[2] = 0x09;
    pkt[3] = static_cast<uint8_t>(deg & 0xFF);
    pkt[4] = static_cast<uint8_t>((deg >> 8) & 0xFF);
    pkt[5] = trq;
    pkt[6] = 0x64; pkt[7] = 0x64; pkt[8] = 0x64; pkt[9] = 0x64; pkt[10] = 0x64;
    return write_raw_device(h, pkt.data(), pkt.size(), true);
}

void MultiProtocolRouter::clear_pxn_gt_one_leds() {
    if (pxn_hid_fd_ == INVALID_SERIAL) return;
    std::array<uint8_t, 64> rpm_off{};
    rpm_off[0] = 0xD1; rpm_off[1] = 0x00; rpm_off[2] = 0x0F; rpm_off[3] = 0x01;
    std::array<uint8_t, 64> btn1_off{};
    btn1_off[0] = 0xD1; btn1_off[1] = 0x00; btn1_off[2] = 0x0C; btn1_off[3] = 0x11;
    std::array<uint8_t, 64> btn2_off{};
    btn2_off[0] = 0xD1; btn2_off[1] = 0x0C; btn2_off[2] = 0x06; btn2_off[3] = 0x11;
    (void)write_raw_device(pxn_hid_fd_, rpm_off.data(), rpm_off.size(), true);
    (void)write_raw_device(pxn_hid_fd_, btn1_off.data(), btn1_off.size(), true);
    (void)write_raw_device(pxn_hid_fd_, btn2_off.data(), btn2_off.size(), true);
}

void MultiProtocolRouter::send_pxn_gt_one_leds(const DashState& dash_state) {
    const SerialHandle h = get_pxn_hid_fd();
    if (h == INVALID_SERIAL) return;
    static auto last_rpm_tx = std::chrono::steady_clock::time_point{};
    const auto now = std::chrono::steady_clock::now();

    if (!custom_led_frame_) {
        if (led_prof_last_check_.time_since_epoch().count() == 0 ||
            std::chrono::duration<double>(now - led_prof_last_check_).count() >= 2.0) {
            led_prof_last_check_ = now;
            (void)LedEngine::load_profile(led_engine_.profile_mut(), "wheel_profiles/led_default.ini");
        }
    }
    const double now_sec = std::chrono::duration<double>(now.time_since_epoch()).count();
    const LedFrameOutput computed_frame = custom_led_frame_ ? *custom_led_frame_ : led_engine_.evaluate(dash_state, now_sec);

    static RgbColor last_btn_sent{1, 2, 3};
    const RgbColor cur_btn = computed_frame.active_btn_color;
    if (cur_btn != last_btn_sent) {
        last_btn_sent = cur_btn;
        std::array<uint8_t, 64> btn1{};
        btn1[0] = 0xD1; btn1[1] = 0x00; btn1[2] = 0x0C; btn1[3] = 0x11;
        for (std::size_t i = 0; i < 12; ++i) {
            const std::size_t off = 4U + i * 3U;
            btn1[off] = cur_btn.r; btn1[off + 1] = cur_btn.g; btn1[off + 2] = cur_btn.b;
        }
        std::array<uint8_t, 64> btn2{};
        btn2[0] = 0xD1; btn2[1] = 0x0C; btn2[2] = 0x06; btn2[3] = 0x11;
        for (std::size_t i = 0; i < 6; ++i) {
            const std::size_t off = 4U + i * 3U;
            btn2[off] = cur_btn.r; btn2[off + 1] = cur_btn.g; btn2[off + 2] = cur_btn.b;
        }
        if (!write_raw_device(h, btn1.data(), btn1.size(), true)) {
            close_pxn_hid(); last_btn_sent = RgbColor{1, 2, 3}; return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        (void)write_raw_device(h, btn2.data(), btn2.size(), true);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    static std::array<RgbColor, 15> last_pxn_colors{};
    std::array<RgbColor, 15> cur_pxn_colors{};
    for (std::size_t i = 0; i < 15; ++i) cur_pxn_colors[i] = computed_frame.colors[i];

    const double elapsed_ms = (last_rpm_tx.time_since_epoch().count() == 0)
                                  ? 1000.0
                                  : std::chrono::duration<double, std::milli>(now - last_rpm_tx).count();
    if (cur_pxn_colors == last_pxn_colors && elapsed_ms < 250.0) return;
    last_rpm_tx = now;
    last_pxn_colors = cur_pxn_colors;

    std::array<uint8_t, 64> rpm_bar{};
    rpm_bar[0] = 0xD1; rpm_bar[1] = 0x00; rpm_bar[2] = 0x0F; rpm_bar[3] = 0x01;
    for (std::size_t i = 0; i < 15; ++i) {
        const std::size_t off = 4U + i * 3U;
        rpm_bar[off] = cur_pxn_colors[i].r; rpm_bar[off + 1] = cur_pxn_colors[i].g; rpm_bar[off + 2] = cur_pxn_colors[i].b;
    }
    if (!write_raw_device(h, rpm_bar.data(), rpm_bar.size(), true)) close_pxn_hid();
}

SerialHandle MultiProtocolRouter::get_serial_fd() {
    if (serial_fd_ != INVALID_SERIAL) return serial_fd_;
    if (serial_port_.empty()) return INVALID_SERIAL;
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration<double>(now - ser_last_try_).count() < 2.0) return INVALID_SERIAL;
    ser_last_try_ = now;
#ifdef _WIN32
    std::string port_path = serial_port_;
    if (port_path.rfind("\\\\.\\", 0) != 0) port_path = "\\\\.\\" + port_path;
    HANDLE h = ::CreateFileA(port_path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return INVALID_SERIAL;
    DCB dcb{}; dcb.DCBlength = sizeof(DCB);
    if (::GetCommState(h, &dcb)) {
        dcb.BaudRate = static_cast<DWORD>(serial_baud_);
        dcb.ByteSize = 8; dcb.Parity = NOPARITY; dcb.StopBits = ONESTOPBIT; dcb.fDtrControl = DTR_CONTROL_ENABLE;
        ::SetCommState(h, &dcb);
    }
    COMMTIMEOUTS timeouts{}; timeouts.WriteTotalTimeoutConstant = 20;
    ::SetCommTimeouts(h, &timeouts);
    serial_fd_ = h;
    ser_ready_after_ = now + std::chrono::milliseconds(1500);
#else
    const int fd = ::open(serial_port_.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return INVALID_SERIAL;
    termios tty{};
    if (::tcgetattr(fd, &tty) == 0) {
        speed_t spd = B115200;
        if (serial_baud_ == 9600) spd = B9600;
        else if (serial_baud_ == 57600) spd = B57600;
        else if (serial_baud_ == 230400) spd = B230400;
        else if (serial_baud_ == 460800) spd = B460800;
        else if (serial_baud_ == 921600) spd = B921600;
        ::cfsetospeed(&tty, spd); ::cfsetispeed(&tty, spd); ::cfmakeraw(&tty); ::tcsetattr(fd, TCSANOW, &tty);
    }
    serial_fd_ = fd;
    ser_ready_after_ = now + std::chrono::milliseconds(1500);
#endif
    return serial_fd_;
}

void MultiProtocolRouter::send_frame(const UdpSocket& out_sock, std::string_view ip_display, uint16_t porta_display,
                                     const DashState& dash_state, std::span<const std::vector<uint8_t>> f1_packets) {
    ++frame_;
    if (enable_f1_udp_ && !ip_display.empty() && porta_display > 0) {
        for (const auto& pkt : f1_packets) {
            if (!pkt.empty()) (void)out_sock.send_to(pkt, ip_display, porta_display);
        }
    }
    if (enable_open_json_udp_ && !ip_display.empty() && open_json_port_ > 0) {
        std::ostringstream js;
        js << "{\"rpm\":" << dash_state.rpm << ",\"max_rpm\":" << dash_state.max_rpm
           << ",\"speed\":" << dash_state.speed << ",\"gear\":\"" << dash_state.gear
           << "\",\"led_pct\":" << dash_state.led_pct << ",\"fuel\":" << dash_state.fuel
           << ",\"tc\":" << dash_state.tc << ",\"abs\":" << dash_state.abs
           << ",\"flag\":\"" << dash_state.flag << "\"}";
        const std::string payload = js.str();
        (void)out_sock.send_to(std::as_bytes(std::span{payload}), ip_display, open_json_port_);
    }
    if (enable_usb_hid_) {
        send_pxn_gt_one_leds(dash_state);
        send_multi_wheel_leds(dash_state);
    }
    if (enable_serial_ && !serial_port_.empty()) {
        const SerialHandle sfd = get_serial_fd();
        if (sfd != INVALID_SERIAL && std::chrono::steady_clock::now() >= ser_ready_after_) {
            McuSerialFrame f{};
            f.rpm = static_cast<uint16_t>(std::clamp(dash_state.rpm, 0, 65535));
            f.max_rpm = static_cast<uint16_t>(std::clamp(dash_state.max_rpm, 1000, 65535));
            f.speed = static_cast<uint16_t>(std::clamp(dash_state.speed, 0, 65535));
            if (dash_state.gear == "R") f.gear = 10;
            else if (dash_state.gear == "N") f.gear = 0;
            else if (!dash_state.gear.empty() && dash_state.gear[0] >= '1' && dash_state.gear[0] <= '9')
                f.gear = static_cast<uint8_t>(dash_state.gear[0] - '0');
            f.ers_pct = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(dash_state.ers)), 0, 100));
            f.ers_flags = static_cast<uint8_t>((dash_state.ers_active ? 1 : 0) | (dash_state.ers_charging ? 2 : 0) | (dash_state.drs ? 4 : 0));
            const double pct = (dash_state.max_rpm > 0) ? std::clamp(static_cast<double>(dash_state.rpm) / dash_state.max_rpm, 0.0, 1.0) : 0.0;
            const int lit = static_cast<int>(std::round(pct * 16.0));
            f.led_bits = (lit > 0) ? static_cast<uint16_t>((1u << std::min(lit, 16)) - 1u) : 0;
            if (dash_state.flag == "yellow") f.flag_code = 1;
            else if (dash_state.flag == "blue") f.flag_code = 2;
            else if (dash_state.flag == "white") f.flag_code = 3;
            else if (dash_state.flag == "checkered") f.flag_code = 4;
            f.spotter = static_cast<uint8_t>((dash_state.spotter_left ? 1 : 0) | (dash_state.spotter_right ? 2 : 0));
            f.fuel_x10 = static_cast<uint16_t>(std::clamp(static_cast<int>(std::lround(dash_state.fuel * 10.0)), 0, 65535));
            f.tc_abs = static_cast<uint8_t>(((dash_state.tc & 0x0F) << 4) | (dash_state.abs & 0x0F));
const auto raw = std::as_bytes(std::span{&f, 1});
uint8_t xsum = 0;
for (std::size_t i = 0; i < raw.size() - 1; ++i) xsum ^= std::to_integer<uint8_t>(raw[i]);
f.checksum = xsum;
if (!write_raw_device(sfd, reinterpret_cast<const uint8_t*>(&f), sizeof(f), false)) close_serial();
}
}
}
} // namespace osw