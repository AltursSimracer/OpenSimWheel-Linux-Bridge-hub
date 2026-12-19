/*
 * OpenSimWheel HUB 2 - Telemetry & Direct Drive Control Suite
 * Copyright (C) 2026 AltursSimracer
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://gnu.org>.
 */

#include "device/pxn/pxn_hid_device.hpp"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
  #include <hidsdi.h>
  #include <setupapi.h>
  #pragma comment(lib, "hid.lib")
  #pragma comment(lib, "setupapi.lib")
#else
  #include <errno.h>
  #include <fcntl.h>
  #include <unistd.h>
#endif

namespace telemetry::device::pxn {

namespace {
#ifndef _WIN32
void drain_hid_nonblock(int fd) noexcept {
    if (fd < 0) return;
    std::array<uint8_t, 64> tmp{};
    while (::read(fd, tmp.data(), tmp.size()) > 0) {}
}
#endif
} // namespace

PxnHidDevice::PxnHidDevice(uint8_t shift_threshold_pct) noexcept
    : shift_threshold_pct_(std::clamp<uint8_t>(shift_threshold_pct, 85, 99)) {}

PxnHidDevice::~PxnHidDevice() {
    close();
}

std::string_view PxnHidDevice::device_name() const noexcept {
    return "PXN_VD10_GT_ONE_HID";
}

bool PxnHidDevice::is_connected() const noexcept {
    return main_handle_ != INVALID_DEV;
}

void PxnHidDevice::set_led_range(uint8_t start_pct, uint8_t shift_pct) noexcept {
    start_threshold_pct_ = start_pct;
    shift_threshold_pct_ = shift_pct;
}

void PxnHidDevice::set_shift_threshold(uint8_t pct) noexcept {
    shift_threshold_pct_ = std::clamp<uint8_t>(pct, 85, 99);
}

void PxnHidDevice::close() noexcept {
#ifdef _WIN32
    if (main_handle_ != INVALID_DEV) {
        ::CloseHandle(main_handle_);
        main_handle_ = INVALID_DEV;
    }
#else
    if (ctrl_handle_ != INVALID_DEV) {
        const auto off_pkt = PxnGtOneProtocol::make_simhub_mode_packet(false);
        ::write(ctrl_handle_, off_pkt.data(), off_pkt.size());
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        ::close(ctrl_handle_);
        ctrl_handle_ = INVALID_DEV;
    }
    if (main_handle_ != INVALID_DEV) {
        ::close(main_handle_);
        main_handle_ = INVALID_DEV;
    }
#endif
    last_btn_color_ = {0, 0, 0};
}

bool PxnHidDevice::open() {
    if (is_connected()) {
        return true;
    }

    const auto now = std::chrono::steady_clock::now();
    if (last_open_try_.time_since_epoch().count() != 0 &&
        std::chrono::duration<double>(now - last_open_try_).count() < 3.0) {
        return false;
    }
    last_open_try_ = now;

#ifdef _WIN32
    GUID hid_guid{};
    ::HidD_GetHidGuid(&hid_guid);
    HDEVINFO dev_info = ::SetupDiGetClassDevsA(&hid_guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (dev_info == INVALID_HANDLE_VALUE) {
        return false;
    }

    SP_DEVICE_INTERFACE_DATA if_data{};
    if_data.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA);

    for (DWORD i = 0; ::SetupDiEnumDeviceInterfaces(dev_info, nullptr, &hid_guid, i, &if_data); ++i) {
        DWORD req_size = 0;
        ::SetupDiGetDeviceInterfaceDetailA(dev_info, &if_data, nullptr, 0, &req_size, nullptr);
        if (req_size == 0) continue;

        std::vector<uint8_t> detail_buf(req_size);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_A*>(detail_buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
        if (!::SetupDiGetDeviceInterfaceDetailA(dev_info, &if_data, detail, req_size, nullptr, nullptr)) continue;

        HANDLE h = ::CreateFileA(detail->DevicePath, GENERIC_WRITE | GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;

        HIDD_ATTRIBUTES attrs{};
        attrs.Size = sizeof(HIDD_ATTRIBUTES);
        if (::HidD_GetAttributes(h, &attrs) && attrs.VendorID == PxnGtOneProtocol::VENDOR_ID) {
            PHIDP_PREPARSED_DATA preparsed = nullptr;
            if (::HidD_GetPreparsedData(h, &preparsed)) {
                HIDP_CAPS caps{};
                if (::HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS && caps.OutputReportByteLength >= 64) {
                    ::HidD_FreePreparsedData(preparsed);
                    ::SetupDiDestroyDeviceInfoList(dev_info);
                    main_handle_ = h;
                    last_keepalive_time_ = now;
                    return true;
                }
                ::HidD_FreePreparsedData(preparsed);
            }
        }
        ::CloseHandle(h);
    }
    ::SetupDiDestroyDeviceInfoList(dev_info);
    return false;
#else
    int fd_main = -1;
    int fd_ctrl = -1;

    for (int idx = 0; idx < 64; ++idx) {
        const std::string hname = "hidraw" + std::to_string(idx);
        const std::string uev_path = "/sys/class/hidraw/" + hname + "/device/uevent";
        const std::string rdesc_path = "/sys/class/hidraw/" + hname + "/device/report_descriptor";

        std::ifstream uev(uev_path);
        if (!uev.is_open()) continue;

        std::string txt((std::istreambuf_iterator<char>(uev)), std::istreambuf_iterator<char>());
        std::transform(txt.begin(), txt.end(), txt.begin(), [](unsigned char c) {
            return static_cast<char>(std::toupper(c));
        });

        if (txt.find("36E6") == std::string::npos || txt.find("4003") == std::string::npos) {
            continue;
        }

        std::ifstream rdesc(rdesc_path, std::ios::binary);
        if (!rdesc.is_open()) continue;
        std::string rbytes((std::istreambuf_iterator<char>(rdesc)), std::istreambuf_iterator<char>());
        const std::size_t sz = rbytes.size();

        const std::string dev_path = "/dev/" + hname;
        if ((txt.find("/INPUT0") != std::string::npos || sz >= 1000) && fd_main < 0) {
            fd_main = ::open(dev_path.c_str(), O_RDWR | O_NONBLOCK);
        } else if ((txt.find("/INPUT2") != std::string::npos || sz == 29) && fd_ctrl < 0) {
            fd_ctrl = ::open(dev_path.c_str(), O_RDWR | O_NONBLOCK);
        }
    }

    if (fd_main < 0) {
        if (fd_ctrl >= 0) ::close(fd_ctrl);
        return false;
    }

    main_handle_ = fd_main;
    ctrl_handle_ = fd_ctrl;

    if (ctrl_handle_ >= 0) {
        const auto mode_pkt = PxnGtOneProtocol::make_simhub_mode_packet(true);
        ::write(ctrl_handle_, mode_pkt.data(), mode_pkt.size());
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        drain_hid_nonblock(ctrl_handle_);

        const auto ka_pkt = PxnGtOneProtocol::make_keepalive_packet();
        ::write(ctrl_handle_, ka_pkt.data(), ka_pkt.size());
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        drain_hid_nonblock(ctrl_handle_);
    }

    const auto unlock_seq = PxnGtOneProtocol::make_unlock_sequence();
    for (const auto& cmd : unlock_seq) {
        ::write(main_handle_, cmd.data(), cmd.size());
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        drain_hid_nonblock(main_handle_);
    }

    // Invia subito un frame a zero giri: spegne i 15 LED RPM e illumina i 18 pulsanti di BIANCO
    const auto idle_rep = PxnGtOneProtocol::encode_telemetry(TelemetryFrame{}, 0, 0, shift_threshold_pct_);
    ::write(main_handle_, idle_rep.rpm_bar.data(), 64);
    drain_hid_nonblock(main_handle_);
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
    ::write(main_handle_, idle_rep.buttons_bank1.data(), 64);
    drain_hid_nonblock(main_handle_);
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
    ::write(main_handle_, idle_rep.buttons_bank2.data(), 64);
    drain_hid_nonblock(main_handle_);

    last_keepalive_time_ = now;
    return true;
#endif
}

bool PxnHidDevice::send(const TelemetryFrame& frame) {
    const auto now = std::chrono::steady_clock::now();

    if (last_send_time_.time_since_epoch().count() != 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - last_send_time_).count() < 6) {
        return true;
    }
    last_send_time_ = now;

    if (!is_connected() && !open()) {
        return false;
    }

#ifndef _WIN32
    if (ctrl_handle_ >= 0 &&
        std::chrono::duration_cast<std::chrono::milliseconds>(now - last_keepalive_time_).count() >= 1000) {
        last_keepalive_time_ = now;
        const auto mode_pkt = PxnGtOneProtocol::make_simhub_mode_packet(true);
        ::write(ctrl_handle_, mode_pkt.data(), mode_pkt.size());
        drain_hid_nonblock(ctrl_handle_);
        const auto ka_pkt = PxnGtOneProtocol::make_keepalive_packet();
        ::write(ctrl_handle_, ka_pkt.data(), ka_pkt.size());
        drain_hid_nonblock(ctrl_handle_);
    }
#endif

    const auto elapsed_ms = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now - start_time_).count());

    static float held_rpm = 0.0f;
    const float deadband = 5.0f;
    if (std::abs(frame.rpm - held_rpm) >= deadband || frame.rpm <= 100.0f) {
        held_rpm = frame.rpm;
    }
    TelemetryFrame filtered_frame = frame;
    filtered_frame.rpm = held_rpm;

    const auto reports = PxnGtOneProtocol::encode_telemetry(
        filtered_frame, ++frame_counter_, elapsed_ms, shift_threshold_pct_, start_threshold_pct_);

    const bool update_buttons =
        (reports.button_color != last_btn_color_);

    if (update_buttons) {
        last_btn_color_ = reports.button_color;
        btn_refresh_counter_ = 0;
    }

#ifdef _WIN32
    DWORD written = 0;
    if (!::WriteFile(main_handle_, reports.rpm_bar.data(), 64, &written, nullptr) || written != 64) {
        close();
        return false;
    }
    if (update_buttons) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        ::WriteFile(main_handle_, reports.buttons_bank1.data(), 64, &written, nullptr);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        ::WriteFile(main_handle_, reports.buttons_bank2.data(), 64, &written, nullptr);
    }
    return true;
#else
    const ssize_t wr = ::write(main_handle_, reports.rpm_bar.data(), 64);
    if (wr < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR && errno != EBUSY) {
        close();
        return false;
    }
    drain_hid_nonblock(main_handle_);

    if (update_buttons) {
        std::this_thread::sleep_for(std::chrono::milliseconds(6));
        ::write(main_handle_, reports.buttons_bank1.data(), 64);
        drain_hid_nonblock(main_handle_);
        std::this_thread::sleep_for(std::chrono::milliseconds(6));
        ::write(main_handle_, reports.buttons_bank2.data(), 64);
        drain_hid_nonblock(main_handle_);
    }
    return true;
#endif
}

} // namespace telemetry::device::pxn
