#include "osw/cockpit_theme.hpp"
#include "osw/i18n.hpp"
#include "osw/ini_config.hpp"

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include "osw/user_paths.hpp"
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

struct UsbDeviceEntry {
    std::string vid;
    std::string pid;
    std::string manufacturer;
    std::string product;
    bool selected{false};
    bool rw_accessible{false};
};

[[nodiscard]] fs::path resolve_root_dir(const char* argv0) {
    std::error_code ec;
    fs::path exe = fs::weakly_canonical(argv0 ? argv0 : ".", ec);
    fs::path dir = exe.has_parent_path() ? exe.parent_path() : fs::current_path();
    for (int i = 0; i < 3; ++i) {
        if (fs::exists(dir / "config.ini", ec) || fs::exists(dir / "lang", ec)) return dir;
        if (dir.has_parent_path()) dir = dir.parent_path();
    }
    return fs::current_path();
}

[[nodiscard]] std::string read_trimmed_line(const fs::path& p) {
    std::ifstream f(p);
    std::string line;
    if (f.is_open() && std::getline(f, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) {
            line.pop_back();
        }
    }
    return line;
}

[[nodiscard]] bool is_known_sim_vendor(std::string_view vid, std::string_view name) {
    // VID noti: PXN(11ff), Moza(346e), Fanatec(0eb7), Logitech(046d), Thrustmaster(044f),
    // Simagic/STM(0483, 3670), Arduino(2341, 1a86, 10c4), Heusinkveld/LeoBodnar(1dd2, 16c0)
    constexpr std::string_view known_vids[] = {
        "11ff", "346e", "0eb7", "046d", "044f", "0483", "3670", "2341", "1a86", "10c4", "1dd2", "16c0"
    };
    for (auto kv : known_vids) {
        if (vid == kv) return true;
    }
    std::string low{name};
    std::ranges::transform(low, low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return low.find("wheel") != std::string::npos ||
           low.find("pedal") != std::string::npos ||
           low.find("sim") != std::string::npos ||
           low.find("pxn") != std::string::npos ||
           low.find("moza") != std::string::npos ||
           low.find("fanatec") != std::string::npos ||
           low.find("arduino") != std::string::npos;
}

[[nodiscard]] bool check_hidraw_rw_for_vid_pid(const std::string& vid, const std::string& pid) {
#ifdef _WIN32
    (void)vid; (void)pid;
    return true;
#else
    std::error_code ec;
    const std::string target_needle = vid + ":" + pid;
    std::string upper_needle = target_needle;
    std::ranges::transform(upper_needle, upper_needle.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });

    bool found_any = false;
    for (const auto& entry : fs::directory_iterator("/sys/class/hidraw", ec)) {
        const fs::path uevent = entry.path() / "device" / "uevent";
        std::ifstream f(uevent);
        std::string line;
        bool match = false;
        while (std::getline(f, line)) {
            if (line.find(upper_needle) != std::string::npos || line.find(target_needle) != std::string::npos) {
                match = true;
                break;
            }
        }
        if (match) {
            found_any = true;
            const fs::path dev_node = fs::path("/dev") / entry.path().filename();
            if (::access(dev_node.c_str(), R_OK | W_OK) != 0) {
                return false;
            }
        }
    }
    return found_any;
#endif
}

[[nodiscard]] std::vector<UsbDeviceEntry> scan_usb_devices() {
    std::vector<UsbDeviceEntry> out;
#ifndef _WIN32
    std::error_code ec;
    std::set<std::string> seen_vp;
    for (const auto& entry : fs::directory_iterator("/sys/bus/usb/devices", ec)) {
        const fs::path p = entry.path();
        const std::string vid = read_trimmed_line(p / "idVendor");
        const std::string pid = read_trimmed_line(p / "idProduct");
        if (vid.empty() || pid.empty()) continue;
        if (vid == "1d6b") continue; // Linux Foundation Root Hub

        const std::string key = vid + ":" + pid;
        if (seen_vp.contains(key)) continue;
        seen_vp.insert(key);

        UsbDeviceEntry dev{};
        dev.vid = vid;
        dev.pid = pid;
        dev.manufacturer = read_trimmed_line(p / "manufacturer");
        dev.product = read_trimmed_line(p / "product");
        if (dev.product.empty()) dev.product = "USB Device (" + key + ")";

        const std::string full_name = dev.manufacturer + " " + dev.product;
        dev.selected = is_known_sim_vendor(vid, full_name);
        dev.rw_accessible = check_hidraw_rw_for_vid_pid(vid, pid);
        out.push_back(std::move(dev));
    }
#endif
    return out;
}

[[nodiscard]] std::string build_udev_rules_text(const std::vector<UsbDeviceEntry>& devs) {
    std::ostringstream ss;
    ss << "# Regole udev generate da OpenSimWheel HUB 2 (hidraw + evdev + serial)\n";
    ss << "KERNEL==\"uinput\", MODE=\"0666\", GROUP=\"input\", TAG+=\"uaccess\"\n\n";

    for (const auto& d : devs) {
        if (!d.selected) continue;
        ss << "# " << d.manufacturer << " " << d.product << " (" << d.vid << ":" << d.pid << ")\n";
        ss << "SUBSYSTEM==\"hidraw\", ATTRS{idVendor}==\"" << d.vid << "\", ATTRS{idProduct}==\"" << d.pid
           << "\", MODE=\"0666\", GROUP=\"input\", TAG+=\"uaccess\"\n";
        ss << "SUBSYSTEM==\"input\", ATTRS{idVendor}==\"" << d.vid << "\", ATTRS{idProduct}==\"" << d.pid
           << "\", MODE=\"0666\", GROUP=\"input\", TAG+=\"uaccess\"\n";
        ss << "SUBSYSTEM==\"tty\", ATTRS{idVendor}==\"" << d.vid << "\", ATTRS{idProduct}==\"" << d.pid
           << "\", MODE=\"0666\", GROUP=\"dialout\", TAG+=\"uaccess\"\n\n";
    }
    return ss.str();
}

} // namespace

int main(int argc, char** argv) {
    const fs::path root_dir = resolve_root_dir(argc > 0 ? argv[0] : nullptr);
    const fs::path cfg_path = osw::paths::user_data_dir() / "config.ini";
    const fs::path lang_dir = root_dir / "lang";

    osw::IniConfig cfg;
    (void)cfg.load(cfg_path.string());

    osw::I18nManager i18n;
    i18n.scan_directory(lang_dir);
    (void)i18n.set_language(cfg.get("SETTINGS", "language", "it"));

    std::vector<UsbDeviceEntry> devices = scan_usb_devices();
    std::string status_msg;
    bool status_ok = true;

    #ifndef _WIN32
    osw::theme::prepare_centered_glfw();
#endif
    if (!glfwInit()) return 1;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    #ifdef GLFW_X11_CLASS_NAME
    glfwWindowHintString(GLFW_X11_CLASS_NAME, "opensimwheel-udev-manager");
#endif
#ifdef GLFW_WAYLAND_APP_ID
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "opensimwheel-udev-manager");
#endif
    GLFWwindow* win = glfwCreateWindow(1140, 780, "OpenSimWheel - udev & hidraw Permission Manager", nullptr, nullptr);
    if (!win) { glfwTerminate(); return 1; }
    osw::theme::center_window(win, 1140, 780);
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    osw::theme::load_crisp_font(19.5f);
    osw::theme::apply_cockpit_3d();

    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 330");

    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("##UdevMgrMain", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);

        osw::theme::draw_cockpit_banner(
            i18n.tr_cstr("ud_title", "OSW UDEV & HIDRAW PERMISSION MANAGER"),
            "/etc/udev/rules.d/99-opensimwheel.rules",
            true
        );

        ImGui::SetNextItemWidth(180.0f);
        if (ImGui::BeginCombo(i18n.tr_cstr("language", "Lingua"), i18n.current_code().c_str())) {
            for (const auto& l : i18n.languages()) {
                if (ImGui::Selectable(l.name.c_str(), l.code == i18n.current_code())) {
                    i18n.set_language(l.code);
                    cfg.set("SETTINGS", "language", l.code);
                    (void)cfg.save(cfg_path.string());
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button(i18n.tr_cstr("ud_scan_btn", "Riscansiona Dispositivi USB"))) {
            devices = scan_usb_devices();
        }

        ImGui::Spacing();

        // LISTA DISPOSITIVI USB RILEVATI
        const float ud_avail_h = ImGui::GetContentRegionAvail().y;
        const float usb_card_h = std::max(285.0f, ud_avail_h * 0.50f);
        ImGui::BeginChild("##UsbListCard", ImVec2(0, usb_card_h), true);
        ImGui::TextColored(ImVec4(0.25f, 0.85f, 1.0f, 1.0f), "%s",
            i18n.tr_cstr("ud_devices_sec", "DISPOSITIVI USB RILEVATI (Spunta quelli da sbloccare)"));
        ImGui::Separator();

        for (std::size_t i = 0; i < devices.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            auto& d = devices[i];
            ImGui::Checkbox("##sel", &d.selected);
            ImGui::SameLine();
            ImGui::Text("[%s:%s] %s %s", d.vid.c_str(), d.pid.c_str(), d.manufacturer.c_str(), d.product.c_str());
            ImGui::SameLine();
            if (d.rw_accessible) {
                ImGui::TextColored(ImVec4(0.25f, 0.95f, 0.50f, 1.0f), " -> %s",
                    i18n.tr_cstr("ud_perm_ok", "PERMESSI OK (R/W)"));
            } else {
                ImGui::TextColored(ImVec4(0.98f, 0.72f, 0.20f, 1.0f), " -> %s",
                    i18n.tr_cstr("ud_perm_warn", "RICHIEDE REGOLA UDEV"));
            }
            ImGui::PopID();
        }
        ImGui::EndChild();

        ImGui::Spacing();

        // ANTEPRIMA FILE REGOLE UDEV
        const std::string rules_text = build_udev_rules_text(devices);
        ImGui::BeginChild("##RulesPreviewCard", ImVec2(0, 0.0f), true);
        ImGui::TextColored(ImVec4(0.98f, 0.80f, 0.15f, 1.0f), "%s",
            i18n.tr_cstr("ud_preview_sec", "ANTEPRIMA /etc/udev/rules.d/99-opensimwheel.rules"));
        ImGui::Separator();
        ImGui::TextUnformatted(rules_text.c_str());
        ImGui::EndChild();

        ImGui::Spacing();

        if (ImGui::Button(i18n.tr_cstr("ud_install_btn", "INSTALLA REGOLE UDEV & RICARICA (hidraw / input / tty)"), ImVec2(480, 38))) {
#ifndef _WIN32
            const fs::path tmp_rules = fs::temp_directory_path() / "99-opensimwheel.rules.tmp";
            {
                std::ofstream out(tmp_rules);
                out << rules_text;
            }
            const std::string cmd =
                "pkexec sh -c 'install -m 644 \"" + tmp_rules.string() +
                "\" /etc/udev/rules.d/99-opensimwheel.rules && udevadm control --reload-rules && udevadm trigger'";
            const int rc = std::system(cmd.c_str());
            std::error_code ec;
            fs::remove(tmp_rules, ec);

            if (rc == 0) {
                status_ok = true;
                status_msg = i18n.tr("ud_installed_ok", "Regole udev installate e ricaricate con successo!");
                devices = scan_usb_devices();
            } else {
                status_ok = false;
                status_msg = "[ERR] Operazione annullata o permessi amministratore non concessi.";
            }
#endif
        }
        ImGui::SameLine();
        if (ImGui::Button(i18n.tr_cstr("ud_remove_btn", "Rimuovi Regole"), ImVec2(180, 38))) {
#ifndef _WIN32
            const int rc = std::system("pkexec sh -c 'rm -f /etc/udev/rules.d/99-opensimwheel.rules && udevadm control --reload-rules && udevadm trigger'");
            if (rc == 0) {
                status_ok = true;
                status_msg = i18n.tr("ud_removed_ok", "Regole udev rimosse.");
                devices = scan_usb_devices();
            }
#endif
        }

        if (!status_msg.empty()) {
            ImGui::Spacing();
            ImGui::TextColored(status_ok ? ImVec4(0.3f, 0.95f, 0.5f, 1.0f) : ImVec4(0.95f, 0.35f, 0.35f, 1.0f),
                "%s", status_msg.c_str());
        }

        ImGui::End();

        ImGui::Render();
        int display_w = 0, display_h = 0;
        glfwGetFramebufferSize(win, &display_w, &display_h);
        glViewport(0, 0, display_w, display_h);
        glClearColor(0.04f, 0.05f, 0.08f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(win);
    }

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
