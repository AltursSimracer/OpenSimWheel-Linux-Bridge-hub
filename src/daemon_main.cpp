#include "osw/hub_engine.hpp"
#include "osw/udp_socket.hpp"
#include "osw/user_paths.hpp"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

namespace {
std::atomic<bool> g_quit{false};

void on_signal(int) {
    g_quit.store(true, std::memory_order_release);
}
} // namespace

int main() {
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    const auto user_dir = osw::paths::user_data_dir();
    osw::HubEngine engine(user_dir);
    if (!engine.initialize()) {
        std::fprintf(stderr, "[osw_engine_daemon] Errore inizializzazione engine.\n");
        return 1;
    }

    // Porta locale di controllo (solo 127.0.0.1:55001, invisibile dalla rete esterna)
    osw::UdpSocket ctrl_sock;
    if (!ctrl_sock.bind("127.0.0.1", 55001)) {
        std::fprintf(stderr, "[osw_engine_daemon] Impossibile aprire 127.0.0.1:55001.\n");
        return 1;
    }
    ctrl_sock.set_non_blocking(true);

    if (engine.main_config().get_bool("HUB_SETTINGS", "auto_start_engine", true)) {
        (void)engine.start();
    }

    std::printf("[osw_engine_daemon] Attivo su 127.0.0.1:55001 (Config: %s)\n",
                engine.main_config_path().string().c_str());

    char rx[256]{};
    std::string sender_ip;
    uint16_t sender_port = 0;

    while (!g_quit.load(std::memory_order_acquire)) {
        const ssize_t n = ctrl_sock.recv_from(rx, sizeof(rx) - 1, &sender_ip, &sender_port);
        if (n > 0 && sender_ip == "127.0.0.1") {
            rx[n] = '\0';
            std::string cmd(rx);
            while (!cmd.empty() && (cmd.back() == '\r' || cmd.back() == '\n' || cmd.back() == ' ')) {
                cmd.pop_back();
            }

            if (cmd == "START") {
                (void)engine.start();
            } else if (cmd == "STOP") {
                engine.stop();
            } else if (cmd == "QUIT") {
                g_quit.store(true, std::memory_order_release);
            }

            if (cmd == "STATUS" || cmd == "START" || cmd == "STOP") {
                const auto st = engine.snapshot_state();
                char reply[512]{};
                std::snprintf(reply, sizeof(reply),
                    "{\"running\":%d,\"sim\":\"%s\",\"rpm\":%d,\"max_rpm\":%d,\"speed\":%d,\"gear\":\"%s\",\"packets\":%llu,\"hz\":%.1f}",
                    engine.is_running() ? 1 : 0,
                    st.sim.c_str(), st.rpm, st.max_rpm, st.speed, st.gear.c_str(),
                    static_cast<unsigned long long>(st.packets), st.hz);
                (void)ctrl_sock.send_to(reply, std::strlen(reply), sender_ip, sender_port);
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    engine.stop();
    std::printf("[osw_engine_daemon] Arresto completato.\n");
    return 0;
}