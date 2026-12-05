#include <atomic>
#include <csignal>
#include <ctime>
#include <iostream>
#include <string>

#include "ps4guard/engine/guard_engine.hpp"
#include "ps4guard/hal/posix_fs.hpp"
#include "ps4guard/runtime/daemon_runtime.hpp"
#include "ps4guard/security/auth_manager.hpp"
#include "ps4guard/storage/state_store.hpp"

namespace {

using namespace ps4guard;

std::atomic<bool> g_stop_requested{false};

void handle_signal(int) {
    g_stop_requested.store(true, std::memory_order_relaxed);
}

// Host HAL backed by real Linux clocks and crash-safe POSIX filesystem, simulating an
// active child gameplay session so every /api/v1/* endpoint can be exercised live via curl.
class HostPreviewHal final : public ISystemHal {
public:
    UserId active_user = 200;
    ForegroundApp active_app{10, "CUSA05000", false};

    UserId get_foreground_user() const override { return active_user; }
    ForegroundApp get_foreground_app() const override { return active_app; }

    bool terminate_app(AppId app_id) override {
        std::cout << "[HOST HAL] Terminated AppId=" << app_id
                  << " TitleId=" << active_app.title_id << '\n';
        if (active_app.app_id == app_id) {
            active_app = ForegroundApp{kNoActiveAppId, "NPXS20001", true};
        }
        return true;
    }

    void show_notification(const std::string& message) override {
        std::cout << "[PS4 NOTIFY] " << message << '\n';
    }

    ClockSample read_clocks() const override {
        timespec mono{};
        timespec wall{};
        ::clock_gettime(CLOCK_MONOTONIC, &mono);
        ::clock_gettime(CLOCK_REALTIME, &wall);
        return ClockSample{static_cast<Seconds>(mono.tv_sec), static_cast<Seconds>(wall.tv_sec)};
    }

    bool is_kill_switch_present() const override { return false; }

    bool read_file(const std::string& path, std::string& out_content) const override {
        return posix_fs::read_file(path, out_content);
    }

    bool atomic_write_file(const std::string& path, const std::string& content) override {
        return posix_fs::atomic_write_file(path, content);
    }
};

PolicyConfig create_default_policy() {
    PolicyConfig cfg;
    cfg.admin_user_ids.insert(100);

    UserPolicy child;
    child.user_id = 200;
    child.display_name = "Child";
    child.default_action = AppPolicyAction::Allow;
    child.daily_total_limit_sec = 7200;
    child.session_limit_sec = 3600;
    child.cooldown_duration_sec = 1800;
    child.warning_thresholds_sec = {300, 60};
    child.app_rules["NPXS20102"] = AppRule{AppPolicyAction::Block, 0};       // Web Browser
    child.app_rules["CUSA11993"] = AppRule{AppPolicyAction::Limited, 1800};  // Spider-Man
    child.app_rules["CUSA05000"] = AppRule{AppPolicyAction::Allow, 0};       // LEGO

    cfg.user_policies[200] = child;
    return cfg;
}

}  // namespace

int main(int argc, char** argv) {
    std::string data_dir = "/tmp/ps4guard_host";
    std::uint16_t port = 8844;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--data-dir" && i + 1 < argc) {
            data_dir = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            port = static_cast<std::uint16_t>(std::stoul(argv[++i]));
        }
    }

    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    HostPreviewHal hal;
    StateStore store(hal, data_dir + "/policy.json", data_dir + "/state.json");
    security::MonocypherCryptoProvider crypto;
    security::AuthManager auth(hal, crypto, data_dir + "/auth.json");

    if (!auth.initialize()) {
        std::cerr << "[FATAL] Failed to initialize auth.json (file may be corrupted).\n";
        return 1;
    }

    PolicyConfig policy;
    const StoreResult pol_res = store.load_policy(policy);
    if (pol_res.status == StoreStatus::NotFound) {
        policy = create_default_policy();
        (void)store.save_policy(policy);
    } else if (!pol_res.ok()) {
        std::cerr << "[WARN] Policy load failed (" << pol_res.error << "), using defaults.\n";
        policy = create_default_policy();
    }

    GuardEngine engine(hal, std::move(policy));
    RuntimeSnapshot snap;
    if (store.load_runtime_snapshot(snap).ok()) {
        engine.restore_runtime_snapshot(std::move(snap));
    }

    runtime::RuntimeConfig cfg;
    cfg.bind_address = "127.0.0.1";
    cfg.port = port;
    cfg.tick_interval_ms = 1000;
    cfg.periodic_flush_sec = 30;

    runtime::DaemonRuntime daemon(hal, engine, store, auth, cfg);
    if (!daemon.start()) {
        std::cerr << "[FATAL] Could not bind HTTP server on 127.0.0.1:" << port << '\n';
        return 1;
    }

    std::cout << "=== PS4Guard Host Control Daemon ===\n"
              << "Listening on : http://127.0.0.1:" << daemon.bound_port() << '\n'
              << "Data dir     : " << data_dir << '\n'
              << "Simulated    : Child (200) playing CUSA05000 (LEGO)\n"
              << "Default PIN  : " << (auth.must_change_pin() ? "1234 (ROTATION REQUIRED)" : "Custom PIN active")
              << "\nPress Ctrl+C for clean shutdown & state flush.\n";

    while (!g_stop_requested.load(std::memory_order_relaxed)) {
        daemon.run_once(200);
    }

    std::cout << "\n[SHUTDOWN] Flushing state and stopping server...\n";
    daemon.stop();
    return 0;
}