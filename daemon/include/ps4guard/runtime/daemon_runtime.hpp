#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include "ps4guard/api/api_router.hpp"
#include "ps4guard/api/http_server.hpp"
#include "ps4guard/domain/types.hpp"
#include "ps4guard/engine/guard_engine.hpp"
#include "ps4guard/hal/system_hal.hpp"
#include "ps4guard/security/auth_manager.hpp"
#include "ps4guard/storage/state_store.hpp"

namespace ps4guard::runtime {

struct RuntimeConfig {
    std::string bind_address = "0.0.0.0";
    std::uint16_t port = 8844;
    int tick_interval_ms = 1000;
    // Limits non-urgent state.json flushes to protect PS4 5400 RPM HDD longevity/performance.
    Seconds periodic_flush_sec = 30;
    bool dry_run_mode = false;
    bool allow_remote_shutdown = false;
    std::string www_root;
};

// Single-threaded event loop driving both the 1 Hz GuardEngine enforcement cycle and
// the non-blocking HTTP control plane without worker threads or lock contention.
class DaemonRuntime {
public:
    DaemonRuntime(ISystemHal& hal,
                  GuardEngine& engine,
                  StateStore& store,
                  security::AuthManager& auth,
                  RuntimeConfig config = RuntimeConfig{});

    bool start();
    void run_once(int max_poll_ms = 250);
    void stop();

    bool is_running() const { return running_; }
    bool shutdown_requested() const { return shutdown_requested_; }
    std::uint16_t bound_port() const { return server_.bound_port(); }

private:
    void flush_state(Seconds mono_now_sec);

    ISystemHal& hal_;
    GuardEngine& engine_;
    StateStore& store_;
    api::ApiRouter router_;
    api::HttpServer server_;
    RuntimeConfig config_;

    bool running_ = false;
    bool shutdown_requested_ = false;
    bool state_dirty_ = false;
    bool last_tamper_latched_ = false;
    bool has_last_tick_outcome_ = false;
    TickOutcome last_tick_outcome_ = TickOutcome::OnHomeScreen;
    Seconds last_flush_mono_sec_ = 0;
    std::chrono::steady_clock::time_point next_tick_at_{};
};

}  // namespace ps4guard::runtime