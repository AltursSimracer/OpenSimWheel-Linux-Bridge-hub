#pragma once
#include "osw/udp_socket.hpp"
#include "osw/dash_state.hpp"
#include "osw/led_profile.hpp"
#include <string>
#include <initializer_list>
#include <span>
#include <string_view>
#include <vector>
#include <cstdint>
#include <chrono>

#ifdef _WIN32
    #include <windows.h>
#endif

namespace osw {

    #pragma pack(push, 1)
    struct McuSerialFrame {
        uint8_t  magic1{0xAA};
        uint8_t  magic2{0x55};
        uint16_t rpm{0};
        uint16_t max_rpm{8500};
        uint16_t speed{0};
        uint8_t  gear{0};
        uint8_t  ers_pct{0};
        uint8_t  ers_flags{0};
        uint16_t led_bits{0};
        uint8_t  flag_code{0};
        uint8_t  spotter{0};
        uint16_t fuel_x10{0};
        uint8_t  tc_abs{0};
        uint8_t  checksum{0};
    };
    #pragma pack(pop)
    static_assert(sizeof(McuSerialFrame) == 19, "McuSerialFrame deve essere esattamente 19 byte");

#ifdef _WIN32
    using SerialHandle = HANDLE;
    inline const SerialHandle INVALID_SERIAL = INVALID_HANDLE_VALUE;
#else
    using SerialHandle = int;
    constexpr SerialHandle INVALID_SERIAL = -1;
#endif

    enum class WheelBrand : uint8_t {
        NONE = 0,
        PXN = 1,
        LOGITECH = 2,
        FANATEC = 3,
        MOZA = 4,
        SIMAGIC = 5
    };

    class MultiProtocolRouter {
    public:
        MultiProtocolRouter() = default;
        ~MultiProtocolRouter();

        void configure(bool enable_f1, bool enable_json, uint16_t json_port,
                       std::string_view serial_port, int serial_baud,
                       bool enable_usb_hid = true, bool enable_serial = true);

        void send_frame(const UdpSocket& out_sock,
                        std::string_view ip_display,
                        uint16_t porta_display,
                        const DashState& dash_state,
                        std::span<const std::vector<uint8_t>> f1_packets = {});

        void send_frame(const UdpSocket& out_sock,
                        std::string_view ip_display,
                        uint16_t porta_display,
                        const DashState& dash_state,
                        std::initializer_list<std::vector<uint8_t>> f1_packets) {
            send_frame(out_sock, ip_display, porta_display, dash_state,
                       std::span<const std::vector<uint8_t>>{f1_packets.begin(), f1_packets.size()});
        }

        void send_pxn_gt_one_leds(const DashState& dash_state);
        void set_custom_led_frame(const LedFrameOutput* custom_frame) noexcept { custom_led_frame_ = custom_frame; }
        void reload_led_profile();
        void set_led_studio_mode(bool active) noexcept;
        void send_multi_wheel_leds(const DashState& dash_state);
        void clear_pxn_gt_one_leds();
        bool write_pxn_hardware_center();
        bool write_pxn_hardware_angle(int degrees, int torque_pct = 100);
        void maintain_wheel_link(const DashState& dash_state, bool game_running);
        [[nodiscard]] bool is_wheel_connected() const noexcept { return pxn_hid_fd_ != INVALID_SERIAL || wheel_hid_fd_ != INVALID_SERIAL; }
    private:
        SerialHandle get_serial_fd();
        void close_serial();

        SerialHandle get_pxn_hid_fd();
        void close_pxn_hid();

        SerialHandle get_wheel_hid_fd();
        void close_wheel_hid();

        uint32_t frame_{0};
        LedEngine led_engine_{};
        const LedFrameOutput* custom_led_frame_{nullptr};
        bool is_led_studio_{false};
        std::chrono::steady_clock::time_point led_prof_last_check_{};
        SerialHandle serial_fd_{INVALID_SERIAL};
        std::chrono::steady_clock::time_point ser_last_try_{};
        std::chrono::steady_clock::time_point ser_ready_after_{};

        SerialHandle pxn_hid_fd_{INVALID_SERIAL};
        SerialHandle pxn_ctrl_fd_{INVALID_SERIAL};
        std::chrono::steady_clock::time_point pxn_last_try_{};
        std::chrono::steady_clock::time_point pxn_keepalive_ts_{};
        std::chrono::steady_clock::time_point pxn_white_until_{};

        SerialHandle wheel_hid_fd_{INVALID_SERIAL};
        WheelBrand wheel_brand_{WheelBrand::NONE};
        std::chrono::steady_clock::time_point wheel_last_try_{};

        bool enable_f1_udp_{true};
        bool enable_open_json_udp_{true};
        bool enable_usb_hid_{true};
        bool enable_serial_{true};
        uint16_t open_json_port_{20778};
        std::string serial_port_;
        int serial_baud_{115200};
    };

} // namespace osw
