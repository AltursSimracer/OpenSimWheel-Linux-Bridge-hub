#include "imgui.h"
#include "pxn_motorsport_addon.hpp"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>

#include <linux/input.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <dirent.h>

#include <array>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

struct DDDeviceState {
    bool connected = false;
    std::string name = "Nessuna base rilevata";
    std::string event_path;
    std::string hid_main_path;
    std::string hid_ctrl_path;

    int event_fd = -1;
    std::vector<int> all_event_fds;
    int hid_main_fd = -1;
    int hid_ctrl_fd = -1;

    int abs_min = -32768;
    int abs_max = 32767;
    int raw_steer = 0;
    float steer_norm = 0.0f;
    float raw_steer_norm = 0.0f;
    float center_offset = 0.0f;
    int steering_range_deg = 540;

    int ff_gain = 85;
    int max_torque_cap = 100;
    float ffb_linearity = 1.0f;
    int perm_damper = 0;
    int perm_friction = 0;
    int perm_inertia = 0;
    int perm_spring = 0;

    int id_damper = -1;
    int id_friction = -1;
    int id_inertia = -1;
    int id_spring = -1;

    int active_test_id = -1;
    float test_strength = 0.30f;

    std::vector<std::string> hid_log;
};

static void add_log(DDDeviceState& st, const std::string& msg) {
    st.hid_log.push_back(msg);
    if (st.hid_log.size() > 50) st.hid_log.erase(st.hid_log.begin());
}

static std::string hex_dump(const uint8_t* data, int len) {
    std::ostringstream oss;
    oss << std::hex << std::uppercase << std::setfill('0');
    for (int i = 0; i < len; ++i) oss << std::setw(2) << (int)data[i] << " ";
    return oss.str();
}

static void apply_master_gain(DDDeviceState& st) {
    if (st.event_fd < 0) return;
    float effective = (st.ff_gain / 100.0f) * (st.max_torque_cap / 100.0f);
    struct input_event ie{};
    ie.type = EV_FF;
    ie.code = FF_GAIN;
    ie.value = static_cast<int32_t>(std::clamp(effective, 0.0f, 1.0f) * 0xFFFF);
    ::write(st.event_fd, &ie, sizeof(ie));
}

static void update_continuous_condition(int fd, int& eff_id, uint16_t type, int pct) {
    if (fd < 0) return;
    if (pct <= 0) {
        if (eff_id >= 0) {
            struct input_event stop{};
            stop.type = EV_FF; stop.code = static_cast<uint16_t>(eff_id); stop.value = 0;
            ::write(fd, &stop, sizeof(stop));
            ::ioctl(fd, EVIOCRMFF, eff_id);
            eff_id = -1;
        }
        return;
    }
    struct ff_effect eff{};
    eff.id = static_cast<int16_t>(eff_id);
    eff.type = type;
    eff.direction = 0x4000;
    int16_t coeff = static_cast<int16_t>((std::clamp(pct, 1, 100) / 100.0f) * 0x7FFF);
    eff.u.condition[0].right_saturation = 0x7FFF;
    eff.u.condition[0].left_saturation = 0x7FFF;
    eff.u.condition[0].right_coeff = coeff;
    eff.u.condition[0].left_coeff = coeff;
    eff.replay.length = 0;

    if (::ioctl(fd, EVIOCSFF, &eff) >= 0) {
        bool was_new = (eff_id < 0);
        eff_id = eff.id;
        if (was_new) {
            struct input_event play{};
            play.type = EV_FF; play.code = static_cast<uint16_t>(eff_id); play.value = 1;
            ::write(fd, &play, sizeof(play));
        }
    }
}

static void sync_all_filters(DDDeviceState& st) {
    update_continuous_condition(st.event_fd, st.id_damper, FF_DAMPER, st.perm_damper);
    update_continuous_condition(st.event_fd, st.id_friction, FF_FRICTION, st.perm_friction);
    update_continuous_condition(st.event_fd, st.id_inertia, FF_INERTIA, st.perm_inertia);
    update_continuous_condition(st.event_fd, st.id_spring, FF_SPRING, st.perm_spring);
}

static void stop_test_effect(DDDeviceState& st) {
    if (st.event_fd >= 0 && st.active_test_id >= 0) {
        struct input_event play{};
        play.type = EV_FF; play.code = static_cast<uint16_t>(st.active_test_id); play.value = 0;
        ::write(st.event_fd, &play, sizeof(play));
        ::ioctl(st.event_fd, EVIOCRMFF, st.active_test_id);
        st.active_test_id = -1;
    }
}

static void trigger_pulse_test(DDDeviceState& st, int mode) {
    if (st.event_fd < 0) return;
    stop_test_effect(st);
    if (mode == 0) return;

    struct ff_effect eff{};
    eff.id = -1;
    int16_t level = static_cast<int16_t>(std::clamp(st.test_strength, 0.05f, 0.85f) * 32767.0f);
    if (mode == 1 || mode == 2) {
        eff.type = FF_CONSTANT;
        eff.direction = 0x4000;
        eff.u.constant.level = (mode == 1) ? -level : level;
        eff.replay.length = 2000;
    } else if (mode == 3) {
        eff.type = FF_PERIODIC;
        eff.direction = 0x4000;
        eff.u.periodic.waveform = FF_SINE;
        eff.u.periodic.period = 40;
        eff.u.periodic.magnitude = level / 2;
        eff.replay.length = 2000;
    }
    if (::ioctl(st.event_fd, EVIOCSFF, &eff) >= 0) {
        struct input_event play{};
        play.type = EV_FF; play.code = static_cast<uint16_t>(eff.id); play.value = 1;
        ::write(st.event_fd, &play, sizeof(play));
        st.active_test_id = eff.id;
    }
}

static void send_hid_ctrl(DDDeviceState& st, const std::vector<uint8_t>& bytes, const std::string& label) {
    if (st.hid_ctrl_fd < 0) { add_log(st, "[ERR] Canale hidraw2 non connesso"); return; }
    std::array<uint8_t, 63> pkt{};
    pkt[0] = 0x01;
    for (size_t i = 0; i < bytes.size() && (i + 1) < pkt.size(); ++i) pkt[i + 1] = bytes[i];
    ssize_t w = ::write(st.hid_ctrl_fd, pkt.data(), pkt.size());
    add_log(st, "TX [" + label + "] (" + std::to_string(w) + "B): " + hex_dump(pkt.data(), 10));
}

static void save_profile(const DDDeviceState& st, const std::string& fn) {
    std::ofstream o(fn);
    o << "deg=" << st.steering_range_deg << "\ngain=" << st.ff_gain << "\ncap=" << st.max_torque_cap
      << "\nlin=" << st.ffb_linearity << "\ndamper=" << st.perm_damper << "\nfriction=" << st.perm_friction
      << "\ninertia=" << st.perm_inertia << "\nspring=" << st.perm_spring << "\noffset=" << st.center_offset << "\n";
}

static void load_profile(DDDeviceState& st, const std::string& fn) {
    std::ifstream in(fn);
    if (!in.is_open()) return;
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('='); if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "deg") st.steering_range_deg = std::stoi(v);
        else if (k == "gain") st.ff_gain = std::stoi(v);
        else if (k == "cap") st.max_torque_cap = std::stoi(v);
        else if (k == "lin") st.ffb_linearity = std::stof(v);
        else if (k == "damper") st.perm_damper = std::stoi(v);
        else if (k == "friction") st.perm_friction = std::stoi(v);
        else if (k == "inertia") st.perm_inertia = std::stoi(v);
        else if (k == "spring") st.perm_spring = std::stoi(v);
        else if (k == "offset") st.center_offset = std::stof(v);
    }
    apply_master_gain(st); sync_all_filters(st);
}

static void scan_devices(DDDeviceState& st) {
    stop_test_effect(st);
    for (int fd : st.all_event_fds) { if (fd >= 0) ::close(fd); }
    st.all_event_fds.clear();
    st.event_fd = -1;
    if (st.hid_main_fd >= 0) { ::close(st.hid_main_fd); st.hid_main_fd = -1; }
    if (st.hid_ctrl_fd >= 0) { ::close(st.hid_ctrl_fd); st.hid_ctrl_fd = -1; }
    st.connected = false;
    st.id_damper = st.id_friction = st.id_inertia = st.id_spring = -1;

    DIR* dir = ::opendir("/dev/input");
    if (dir) {
        struct dirent* ent;
        while ((ent = ::readdir(dir)) != nullptr) {
            std::string fn = ent->d_name;
            if (fn.rfind("event", 0) != 0) continue;
            std::string full = "/dev/input/" + fn;
            int fd = ::open(full.c_str(), O_RDWR | O_NONBLOCK);
            if (fd < 0) continue;
            char devname[256] = "";
            ::ioctl(fd, EVIOCGNAME(sizeof(devname)), devname);
            std::string sname(devname);
            if (sname.find("VD10") != std::string::npos) {
                st.all_event_fds.push_back(fd);
                unsigned long ff_bits[4] = {0};
                ::ioctl(fd, EVIOCGBIT(EV_FF, sizeof(ff_bits)), ff_bits);
                struct input_absinfo absx{};
                if (::ioctl(fd, EVIOCGABS(ABS_X), &absx) >= 0 && (absx.maximum - absx.minimum) > 100) {
                    st.abs_min = absx.minimum; st.abs_max = absx.maximum; st.raw_steer = absx.value;
                }
                if ((ff_bits[0] != 0 || ff_bits[1] != 0) || st.event_fd < 0) {
                    st.event_fd = fd; st.event_path = full; st.name = sname; st.connected = true;
                }
                add_log(st, "[OK] Nodo " + fn + " (" + sname + ")");
            } else {
                ::close(fd);
            }
        }
        ::closedir(dir);
    }

    DIR* hdir = ::opendir("/sys/class/hidraw");
    if (hdir) {
        struct dirent* ent;
        while ((ent = ::readdir(hdir)) != nullptr) {
            std::string hname = ent->d_name;
            if (hname.rfind("hidraw", 0) != 0) continue;
            std::ifstream uev("/sys/class/hidraw/" + hname + "/device/uevent");
            if (!uev.is_open()) continue;
            std::string txt((std::istreambuf_iterator<char>(uev)), std::istreambuf_iterator<char>());
            std::transform(txt.begin(), txt.end(), txt.begin(), [](unsigned char c){ return std::toupper(c); });
            if (txt.find("36E6") == std::string::npos || txt.find("4003") == std::string::npos) continue;

            std::ifstream rdesc("/sys/class/hidraw/" + hname + "/device/report_descriptor", std::ios::binary);
            std::string rbytes((std::istreambuf_iterator<char>(rdesc)), std::istreambuf_iterator<char>());
            std::string devp = "/dev/" + hname;

            if ((txt.find("/INPUT0") != std::string::npos || rbytes.size() >= 1000) && st.hid_main_fd < 0) {
                st.hid_main_fd = ::open(devp.c_str(), O_RDWR | O_NONBLOCK);
                if (st.hid_main_fd >= 0) { st.hid_main_path = devp; add_log(st, "[OK] HID LED/Main: " + devp); }
            } else if ((txt.find("/INPUT2") != std::string::npos || rbytes.size() == 29) && st.hid_ctrl_fd < 0) {
                st.hid_ctrl_fd = ::open(devp.c_str(), O_RDWR | O_NONBLOCK);
                if (st.hid_ctrl_fd >= 0) { st.hid_ctrl_path = devp; add_log(st, "[OK] HID Ctrl (63B): " + devp); }
            }
        }
        ::closedir(hdir);
    }
    if (st.connected) { apply_master_gain(st); sync_all_filters(st); }
}

static void poll_hardware(DDDeviceState& st) {
    for (int fd : st.all_event_fds) {
        if (fd < 0) continue;
        struct input_event ev{};
        while (::read(fd, &ev, sizeof(ev)) == sizeof(ev)) {
            if (ev.type == EV_ABS && (ev.code == ABS_X || ev.code == ABS_WHEEL)) {
                st.raw_steer = ev.value;
                float mid = (st.abs_max + st.abs_min) * 0.5f;
                float half = (st.abs_max - st.abs_min) * 0.5f;
                if (half > 1.0f) {
                    st.raw_steer_norm = std::clamp((ev.value - mid) / half, -1.0f, 1.0f);
                    st.steer_norm = std::clamp(st.raw_steer_norm - st.center_offset, -1.0f, 1.0f);
                }
            }
        }
    }
    if (st.hid_ctrl_fd >= 0) {
        std::array<uint8_t, 64> buf{};
        ssize_t r = ::read(st.hid_ctrl_fd, buf.data(), buf.size());
        if (r > 0) add_log(st, "RX (" + std::to_string(r) + "B): " + hex_dump(buf.data(), std::min<int>(r, 12)));
    }
}

int main(int, char**) {
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = #ifdef GLFW_X11_CLASS_NAME
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "opensimwheel-ffb");
    glfwWindowHintString(GLFW_X11_INSTANCE_NAME, "opensimwheel-ffb");
#endif
#ifdef GLFW_WAYLAND_APP_ID
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "opensimwheel-ffb");
#endif
    glfwCreateWindow(1020, 660, "OpenSimWheel FFB Control — Direct Drive Suite", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 1; }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.0f; style.FrameRounding = 6.0f; style.GrabRounding = 6.0f; style.ChildRounding = 8.0f;
    style.FramePadding = ImVec2(10, 6); style.ItemSpacing = ImVec2(10, 8);
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.055f, 0.065f, 0.085f, 1.0f);
    style.Colors[ImGuiCol_ChildBg] = ImVec4(0.080f, 0.095f, 0.125f, 1.0f);
    style.Colors[ImGuiCol_Border] = ImVec4(0.16f, 0.22f, 0.30f, 1.0f);
    style.Colors[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.15f, 0.20f, 1.0f);
    style.Colors[ImGuiCol_Button] = ImVec4(0.13f, 0.18f, 0.25f, 1.0f);
    style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.00f, 0.55f, 0.72f, 1.0f);
    style.Colors[ImGuiCol_Tab] = ImVec4(0.10f, 0.13f, 0.18f, 1.0f);
    style.Colors[ImGuiCol_TabActive] = ImVec4(0.00f, 0.62f, 0.78f, 1.0f);
    style.Colors[ImGuiCol_SliderGrab] = ImVec4(0.00f, 0.90f, 1.00f, 1.0f);
    pxn_theme_modern::apply_modern_cockpit_theme();

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    DDDeviceState st;
    scan_devices(st);
    load_profile(st, "profile.ini");
    char custom_hex[256] = "81 02 00 00 00 00";
    pxn_addon::AutoCenterState auto_center;

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        poll_hardware(st);
        pxn_addon::update_auto_center_sequence(st, auto_center, send_hid_ctrl, add_log, save_profile);

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("SuiteDD", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
        pxn_theme_modern::draw_cockpit_backdrop(ImGui::GetIO().DisplaySize);
        ImGui::SetCursorPos(ImVec2(22, 18));

        pxn_addon::draw_racing_header_art(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(), ImGui::GetContentRegionAvail().x, st.connected);
        ImGui::Dummy(ImVec2(66, 0)); ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.0f, 0.92f, 1.0f, 1.0f), "OPENSIMWHEEL FFB CONTROL");
        ImGui::SameLine();
        {
            ImDrawList* hdl = ImGui::GetWindowDrawList();
            ImVec2 lp = ImGui::GetCursorScreenPos();
            ImVec2 lc(lp.x + 14, lp.y + 10);
            hdl->AddCircleFilled(lc, 10.0f, st.connected ? IM_COL32(40, 255, 110, 65) : IM_COL32(255, 60, 60, 65), 24);
            hdl->AddCircleFilled(lc, 5.5f, st.connected ? IM_COL32(50, 255, 120, 255) : IM_COL32(255, 70, 70, 255), 24);
            ImGui::Dummy(ImVec2(26, 20));
            ImGui::SameLine();
            if (st.connected) ImGui::TextColored(ImVec4(0.85f, 0.95f, 1.0f, 1.0f), "%s", st.name.c_str());
            else ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "Nessuna Base Direct Drive Rilevata");
        }
        ImGui::SameLine(ImGui::GetWindowWidth() - 310);
        if (ImGui::Button("Rileva Hardware", ImVec2(140, 0))) scan_devices(st);
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.8f, 0.15f, 0.15f, 1.0f));
        if (ImGui::Button("STOP EMERGENZA", ImVec2(145, 0))) {
            stop_test_effect(st);
            st.perm_damper = st.perm_friction = st.perm_inertia = st.perm_spring = 0;
            sync_all_filters(st);
        }
        ImGui::PopStyleColor();
        ImGui::Separator();

        ImGui::BeginChild("WheelCol", ImVec2(390, 0), true);
        pxn_theme_modern::draw_panel_bevel_3d(ImGui::GetWindowPos(), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y));
        float current_deg = st.steer_norm * (st.steering_range_deg * 0.5f);
        ImGui::TextColored(ImVec4(0.0f, 0.9f, 1.0f, 1.0f), "TELEMETRIA STERZO LIVE");
        ImGui::Text("Angolo: %.1f°   (Scala: %d°)", current_deg, st.steering_range_deg);

        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImVec2 c(p.x + 180, p.y + 122);
        float r = 94.0f, rad = current_deg * (3.14159265f / 180.0f);
        auto rot = [&](float x, float y) -> ImVec2 {
            return ImVec2(c.x + x * std::cos(rad) - y * std::sin(rad), c.y + x * std::sin(rad) + y * std::cos(rad));
        };
        dl->AddCircle(c, r + 15, IM_COL32(30, 38, 50, 255), 72, 2.0f);
        for (int t = -135; t <= 135; t += 15) {
            float tr = (t - 90) * (3.14159265f / 180.0f);
            dl->AddLine(ImVec2(c.x + std::cos(tr) * (r + 11), c.y + std::sin(tr) * (r + 11)),
                        ImVec2(c.x + std::cos(tr) * (r + 17), c.y + std::sin(tr) * (r + 17)),
                        (t == 0) ? IM_COL32(255, 70, 70, 255) : IM_COL32(70, 85, 105, 255), (t == 0) ? 3.0f : 1.5f);
        }
        dl->AddLine(rot(-r + 6, 0), rot(r - 6, 0), IM_COL32(45, 52, 65, 255), 14.0f);
        dl->AddLine(rot(0, 0), rot(0, r - 18), IM_COL32(45, 52, 65, 255), 14.0f);
        dl->AddCircle(c, r, IM_COL32(38, 44, 54, 255), 72, 13.0f);
        dl->PathClear();
        for (int a = -35; a <= 35; a += 5) { float ar = a * 3.14159265f / 180.0f; dl->PathLineTo(rot(std::cos(ar)*r, std::sin(ar)*r)); }
        dl->PathStroke(IM_COL32(0, 210, 240, 220), 0, 14.0f);
        dl->PathClear();
        for (int a = 145; a <= 215; a += 5) { float ar = a * 3.14159265f / 180.0f; dl->PathLineTo(rot(std::cos(ar)*r, std::sin(ar)*r)); }
        dl->PathStroke(IM_COL32(0, 210, 240, 220), 0, 14.0f);
        dl->AddCircleFilled(c, 26.0f, IM_COL32(22, 26, 34, 255), 36);
        dl->AddCircle(c, 26.0f, IM_COL32(0, 229, 255, 255), 36, 2.5f);
        int lit = static_cast<int>(std::abs(st.steer_norm) * 9.0f);
        for (int i = 0; i < 9; ++i) {
            float lx = (i - 4) * 9.5f, ly = -r + 15.0f;
            ImU32 lcol = (i < 3) ? IM_COL32(40, 230, 110, 255) : (i < 6 ? IM_COL32(255, 190, 0, 255) : IM_COL32(255, 50, 70, 255));
            if (i > lit) lcol = IM_COL32(45, 52, 65, 180);
            dl->AddCircleFilled(rot(lx, ly), 3.2f, lcol, 12);
        }
        dl->AddCircleFilled(rot(0, -r), 6.5f, IM_COL32(255, 55, 55, 255), 16);
        ImGui::Dummy(ImVec2(360, 245));

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.58f, 0.75f, 1.0f));
        if (ImGui::Button("IMPOSTA CENTRO VOLANTE QUI (0.0°)", ImVec2(-1, 36))) {
            st.center_offset = st.raw_steer_norm;
            st.steer_norm = 0.0f;
            save_profile(st, "profile.ini");
            add_log(st, "[OK] Punto Zero calibrato a 0.0 deg e salvato");
        }
        ImGui::PopStyleColor();
        if (ImGui::Button("Azzera Calibrazione Centro", ImVec2(-1, 0))) {
            st.center_offset = 0.0f;
            save_profile(st, "profile.ini");
            add_log(st, "[OK] Calibrazione centro azzerata");
        }
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.05f, 0.62f, 0.35f, 1.0f));
        const char* ac_label = auto_center.running ? "CENTRATURA HARDWARE IN CORSO..." : "AUTO-CENTRA & SALVA ZERO HARDWARE";
        if (ImGui::Button(ac_label, ImVec2(-1, 36)) && !auto_center.running) {
            pxn_addon::start_auto_center_sequence(st, auto_center, add_log);
        }
        ImGui::PopStyleColor();

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Text("Angolo di Rotazione:");
        int degs[] = { 360, 540, 720, 900, 1080 };
        for (int i = 0; i < 5; ++i) {
            if (i > 0) ImGui::SameLine();
            char b[16]; std::snprintf(b, sizeof(b), "%d°", degs[i]);
            if (ImGui::Button(b, ImVec2(64, 0))) { st.steering_range_deg = degs[i]; pxn_addon::write_pxn_hardware_angle(st, degs[i], send_hid_ctrl, add_log); }
        }
        ImGui::SliderInt("##deg", &st.steering_range_deg, 180, 1440, "%d°");
        ImGui::EndChild();
        ImGui::SameLine();

        ImGui::BeginChild("TabsCol", ImVec2(0, 0), true);
        pxn_theme_modern::draw_panel_bevel_3d(ImGui::GetWindowPos(), ImVec2(ImGui::GetWindowPos().x + ImGui::GetWindowSize().x, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y));
        if (ImGui::BeginTabBar("MainTabs")) {
            if (ImGui::BeginTabItem("  Forza & Filtri FFB  ")) {
                ImGui::Spacing();
                pxn_addon::draw_live_gt_car_telemetry(st.steer_norm, st.steering_range_deg);
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.0f, 0.9f, 1.0f, 1.0f), "POTENZA MOTORE DIRECT DRIVE");
                if (ImGui::SliderInt("Guadagno Globale FFB", &st.ff_gain, 0, 100, "%d%%")) apply_master_gain(st);
                if (ImGui::SliderInt("Limitatore Coppia Max", &st.max_torque_cap, 10, 100, "%d%%")) apply_master_gain(st);
                ImGui::SliderFloat("Linearità Curva FFB", &st.ffb_linearity, 0.6f, 1.5f, "%.2f");
                {
                    ImDrawList* gdl = ImGui::GetWindowDrawList();
                    ImVec2 gp = ImGui::GetCursorScreenPos();
                    float gw = ImGui::GetContentRegionAvail().x, gh = 78.0f;
                    gdl->AddRectFilled(gp, ImVec2(gp.x + gw, gp.y + gh), IM_COL32(18, 22, 30, 255), 6.0f);
                    gdl->AddRect(gp, ImVec2(gp.x + gw, gp.y + gh), IM_COL32(45, 58, 75, 255), 6.0f);
                    gdl->PathClear();
                    for (int i = 0; i <= 40; ++i) {
                        float x = i / 40.0f;
                        float y = std::pow(x, st.ffb_linearity) * (st.ff_gain / 100.0f) * (st.max_torque_cap / 100.0f);
                        gdl->PathLineTo(ImVec2(gp.x + 8 + x * (gw - 16), gp.y + gh - 6 - y * (gh - 12)));
                    }
                    gdl->PathStroke(IM_COL32(0, 229, 255, 255), 0, 2.5f);
                    float cur_x = std::abs(st.steer_norm);
                    float cur_y = std::pow(cur_x, st.ffb_linearity) * (st.ff_gain / 100.0f) * (st.max_torque_cap / 100.0f);
                    gdl->AddCircleFilled(ImVec2(gp.x + 8 + cur_x * (gw - 16), gp.y + gh - 6 - cur_y * (gh - 12)), 5.0f, IM_COL32(255, 80, 80, 255));
                    ImGui::Dummy(ImVec2(gw, gh + 4));
                }

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.0f, 0.9f, 1.0f, 1.0f), "FILTRI FISICI INTERNI (ALWAYS-ON IN GIOCO)");
                if (ImGui::SliderInt("Damper (Smorzamento)", &st.perm_damper, 0, 100, "%d%%")) sync_all_filters(st);
                if (ImGui::SliderInt("Friction (Attrito)", &st.perm_friction, 0, 100, "%d%%")) sync_all_filters(st);
                if (ImGui::SliderInt("Inertia (Inerzia)", &st.perm_inertia, 0, 100, "%d%%")) sync_all_filters(st);
                if (ImGui::SliderInt("Return Spring (Ritorno)", &st.perm_spring, 0, 100, "%d%%")) sync_all_filters(st);

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "TEST RAPIDO EFFETTI SUL MOTORE");
                ImGui::SliderFloat("Forza Test", &st.test_strength, 0.05f, 0.85f, "%.0f%%");
                if (ImGui::Button("Impulso SX", ImVec2(115, 0))) trigger_pulse_test(st, 1);
                ImGui::SameLine(); if (ImGui::Button("Impulso DX", ImVec2(115, 0))) trigger_pulse_test(st, 2);
                ImGui::SameLine(); if (ImGui::Button("Vibrazione", ImVec2(115, 0))) trigger_pulse_test(st, 3);
                ImGui::SameLine(); if (ImGui::Button("Stop Test", ImVec2(95, 0))) stop_test_effect(st);
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("  Profili Simulatore  ")) {
                ImGui::Spacing();
                if (ImGui::Button("GT3 / Endurance (540° | Gain 85% | Damper 15%)", ImVec2(-1, 34))) {
                    st.steering_range_deg = 540; st.ff_gain = 85; st.perm_damper = 15; st.perm_friction = 10; st.perm_inertia = 5; st.perm_spring = 0;
                    apply_master_gain(st); sync_all_filters(st);
                }
                if (ImGui::Button("Formula / Prototipi (360° | Gain 75% | Damper 10%)", ImVec2(-1, 34))) {
                    st.steering_range_deg = 360; st.ff_gain = 75; st.perm_damper = 10; st.perm_friction = 5; st.perm_inertia = 0; st.perm_spring = 0;
                    apply_master_gain(st); sync_all_filters(st);
                }
                if (ImGui::Button("Rally / WRC (720° | Gain 80% | Damper 20% | Spring 10%)", ImVec2(-1, 34))) {
                    st.steering_range_deg = 720; st.ff_gain = 80; st.perm_damper = 20; st.perm_friction = 12; st.perm_inertia = 8; st.perm_spring = 10;
                    apply_master_gain(st); sync_all_filters(st);
                }
                if (ImGui::Button("Stradale / Drift (900° | Gain 80% | Spring 15%)", ImVec2(-1, 34))) {
                    st.steering_range_deg = 900; st.ff_gain = 80; st.perm_damper = 10; st.perm_friction = 5; st.perm_inertia = 5; st.perm_spring = 15;
                    apply_master_gain(st); sync_all_filters(st);
                }
                ImGui::Spacing();
                ImGui::Separator();
                if (ImGui::Button("Salva Profilo (profile.ini)", ImVec2(240, 32))) save_profile(st, "profile.ini");
                ImGui::SameLine();
                if (ImGui::Button("Carica Profilo", ImVec2(200, 32))) load_profile(st, "profile.ini");
                ImGui::EndTabItem();
            }

            if (ImGui::BeginTabItem("  Diagnostica & HID PXN  ")) {
                ImGui::Spacing();
                ImGui::Text("Input FFB: %s", st.event_path.empty() ? "N/D" : st.event_path.c_str());
                ImGui::Text("HID Ctrl : %s", st.hid_ctrl_path.empty() ? "N/D" : st.hid_ctrl_path.c_str());
                if (ImGui::Button("SimHub Mode (01 13 04)", ImVec2(200, 0))) send_hid_ctrl(st, {0x13, 0x04, 0x01, 0x01, 0x01, 0x01}, "SimHubMode");
                ImGui::SameLine();
                if (ImGui::Button("KeepAlive (01 81 02)", ImVec2(200, 0))) send_hid_ctrl(st, {0x81, 0x02}, "KeepAlive");

                ImGui::SetNextItemWidth(340);
                ImGui::InputText("##hex", custom_hex, sizeof(custom_hex));
                ImGui::SameLine();
                if (ImGui::Button("Invia HEX", ImVec2(110, 0))) {
                    std::vector<uint8_t> payload; std::istringstream iss(custom_hex); std::string tok;
                    while (iss >> tok) payload.push_back(static_cast<uint8_t>(std::strtoul(tok.c_str(), nullptr, 16)));
                    send_hid_ctrl(st, payload, "CustomHEX");
                }
                ImGui::Separator();
                ImGui::BeginChild("LogBox", ImVec2(0, 0), true);
                for (const auto& line : st.hid_log) ImGui::TextUnformatted(line.c_str());
                if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY()) ImGui::SetScrollHereY(1.0f);
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::EndChild();
        ImGui::End();

        ImGui::Render();
        int dw, dh;
        glfwGetFramebufferSize(window, &dw, &dh);
        glViewport(0, 0, dw, dh);
        glClearColor(0.06f, 0.07f, 0.09f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    stop_test_effect(st);
    st.perm_damper = st.perm_friction = st.perm_inertia = st.perm_spring = 0;
    sync_all_filters(st);
    for (int fd : st.all_event_fds) { if (fd >= 0) ::close(fd); }
    if (st.hid_main_fd >= 0) ::close(st.hid_main_fd);
    if (st.hid_ctrl_fd >= 0) ::close(st.hid_ctrl_fd);
    ImGui_ImplOpenGL3_Shutdown(); ImGui_ImplGlfw_Shutdown(); ImGui::DestroyContext();
    glfwDestroyWindow(window); glfwTerminate();
    return 0;
}
