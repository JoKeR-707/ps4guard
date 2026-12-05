#include "ps4guard/runtime/daemon_runtime.hpp"

#include <algorithm>
#include <utility>

namespace ps4guard::runtime {

DaemonRuntime::DaemonRuntime(ISystemHal& hal,
                             GuardEngine& engine,
                             StateStore& store,
                             security::AuthManager& auth,
                             RuntimeConfig config)
    : hal_(hal),
      engine_(engine),
      store_(store),
      router_(hal,
              engine,
              store,
              auth,
              config.dry_run_mode,
              config.allow_remote_shutdown
                  ? std::function<void()>([this]() { shutdown_requested_ = true; })
                  : std::function<void()>{},
              config.www_root),
      config_(std::move(config)) {}

bool DaemonRuntime::start() {
    if (!server_.start(config_.bind_address, config_.port)) {
        return false;
    }

    const Seconds mono_now = hal_.read_clocks().monotonic_sec;
    last_flush_mono_sec_ = mono_now;
    last_tick_outcome_ = engine_.tick();
    has_last_tick_outcome_ = true;
    last_tamper_latched_ = engine_.is_clock_tamper_latched();

    next_tick_at_ =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(config_.tick_interval_ms);
    running_ = true;
    return true;
}

void DaemonRuntime::run_once(int max_poll_ms) {
    if (!running_) {
        return;
    }

    const auto now_tp = std::chrono::steady_clock::now();
    int wait_ms = 0;
    if (max_poll_ms > 0 && now_tp < next_tick_at_) {
        const auto rem_ns =
            std::chrono::duration_cast<std::chrono::nanoseconds>(next_tick_at_ - now_tp).count();
        // Round up to at least 1 ms so sub-millisecond remainders never busy-spin poll(..., 0).
        const long long rem_ms = (rem_ns + 999999LL) / 1000000LL;
        wait_ms = static_cast<int>(std::clamp<long long>(rem_ms, 1LL, max_poll_ms));
    }

    const Seconds mono_before = hal_.read_clocks().monotonic_sec;
    server_.step(wait_ms, mono_before, [this](const api::HttpRequest& req) {
        return router_.handle(req);
    });

    const Seconds mono_now = (wait_ms > 0) ? hal_.read_clocks().monotonic_sec : mono_before;
    bool urgent_flush = router_.consume_urgent_flush_flag();

    if (std::chrono::steady_clock::now() >= next_tick_at_) {
        const TickOutcome outcome = engine_.tick();
        const bool outcome_changed = (!has_last_tick_outcome_ || outcome != last_tick_outcome_);
        last_tick_outcome_ = outcome;
        has_last_tick_outcome_ = true;
        next_tick_at_ =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(config_.tick_interval_ms);

        const bool tamper_changed = (engine_.is_clock_tamper_latched() != last_tamper_latched_);
        last_tamper_latched_ = engine_.is_clock_tamper_latched();

        if (outcome == TickOutcome::AppTerminatedOnLimit || tamper_changed) {
            urgent_flush = true;
        } else if (outcome == TickOutcome::AppBlocked || outcome == TickOutcome::KillSwitchActive) {
            // Flush immediately on entering blocked/kill-switch state, but avoid 1 Hz fsync
            // storms if the app stays open (e.g., Dry-Run or while closing) or flag remains inserted.
            if (outcome_changed) {
                urgent_flush = true;
            } else {
                state_dirty_ = true;
            }
        } else if (outcome == TickOutcome::AllowedPlaying) {
            state_dirty_ = true;
        } else {
            // Background timers (cooldowns / scheduled locks) advance even on Home Screen.
            for (const auto& [_, st] : engine_.user_states()) {
                if (st.phase == SessionPhase::Cooldown || st.scheduled_lock_remaining_sec > 0) {
                    state_dirty_ = true;
                    break;
                }
            }
        }
    }

    if (urgent_flush) {
        flush_state(mono_now);
    } else if (state_dirty_ && (mono_now - last_flush_mono_sec_) >= config_.periodic_flush_sec) {
        flush_state(mono_now);
    }
}

void DaemonRuntime::stop() {
    if (!running_) {
        return;
    }
    running_ = false;
    flush_state(hal_.read_clocks().monotonic_sec);
    server_.stop();
}

void DaemonRuntime::flush_state(Seconds mono_now_sec) {
    (void)store_.save_runtime_snapshot(engine_.capture_runtime_snapshot());
    state_dirty_ = false;
    last_flush_mono_sec_ = mono_now_sec;
}

}  // namespace ps4guard::runtime