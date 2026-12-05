#include "ps4guard/engine/clock_guard.hpp"

#include <cstdlib>

namespace ps4guard {

TickTiming ClockGuard::advance(const ClockSample& sample) {
    if (!initialized_) {
        initialized_ = true;
        last_mono_sec_ = sample.monotonic_sec;

        if (has_restored_wall_) {
            if (restored_tamper_latched_) {
                // The console clock was already tampered before reboot. Release the latch
                // only if the clock was returned close to our last trusted anchor.
                const Seconds drift_from_saved = std::llabs(sample.wall_sec - restored_wall_sec_);
                if (drift_from_saved <= (kClockTamperThresholdSec / 2)) {
                    trusted_wall_sec_ = sample.wall_sec;
                    tamper_latched_ = false;
                    tamper_wall_offset_sec_ = 0;
                    return TickTiming{0, 0, trusted_wall_sec_, false, false};
                }

                // Stay anchored to the last trusted timestamp so a forward jump carried
                // across a cold reboot cannot forge a day rollover and wipe daily usage.
                trusted_wall_sec_ = restored_wall_sec_;
                tamper_latched_ = true;
                tamper_wall_offset_sec_ = sample.wall_sec - trusted_wall_sec_;
                return TickTiming{0, 0, trusted_wall_sec_, false, false};
            }

            // No prior tamper: reject backward clock jumps across a cold reboot.
            if (sample.wall_sec < restored_wall_sec_) {
                trusted_wall_sec_ = restored_wall_sec_;
                const Seconds offset = sample.wall_sec - trusted_wall_sec_;
                const bool tamper = (std::llabs(offset) > kClockTamperThresholdSec);
                tamper_latched_ = tamper;
                tamper_wall_offset_sec_ = tamper ? offset : 0;
                return TickTiming{0, 0, trusted_wall_sec_, tamper, false};
            }
        }

        trusted_wall_sec_ = sample.wall_sec;
        tamper_latched_ = false;
        tamper_wall_offset_sec_ = 0;
        return TickTiming{0, 0, trusted_wall_sec_, false, false};
    }

    Seconds mono_delta = sample.monotonic_sec - last_mono_sec_;
    if (mono_delta < 0) {
        mono_delta = 0;
    }
    last_mono_sec_ = sample.monotonic_sec;

    trusted_wall_sec_ += mono_delta;

    const bool suspend_suspected = (mono_delta > kMaxTickDeltaSec);
    const Seconds active_play_delta = suspend_suspected ? 0 : mono_delta;

    const Seconds offset = sample.wall_sec - trusted_wall_sec_;
    const Seconds drift = std::llabs(offset);
    bool tamper_triggered = false;

    if (drift > kClockTamperThresholdSec) {
        tamper_wall_offset_sec_ = offset;
        if (!tamper_latched_) {
            tamper_latched_ = true;
            tamper_triggered = true;
        }
    } else if (drift <= (kClockTamperThresholdSec / 2)) {
        tamper_latched_ = false;
        tamper_wall_offset_sec_ = 0;
    } else if (tamper_latched_) {
        tamper_wall_offset_sec_ = offset;
    }

    return TickTiming{
        active_play_delta,
        mono_delta,
        trusted_wall_sec_,
        tamper_triggered,
        suspend_suspected
    };
}

void ClockGuard::restore_state(Seconds saved_wall_sec,
                               bool saved_tamper_latched,
                               Seconds saved_tamper_offset_sec) {
    if (saved_wall_sec <= 0) {
        return;
    }
    has_restored_wall_ = true;
    restored_wall_sec_ = saved_wall_sec;
    restored_tamper_latched_ = saved_tamper_latched;
    restored_tamper_offset_sec_ = saved_tamper_offset_sec;

    if (initialized_) {
        if (saved_wall_sec > trusted_wall_sec_) {
            trusted_wall_sec_ = saved_wall_sec;
        }
        tamper_latched_ = saved_tamper_latched;
        tamper_wall_offset_sec_ = saved_tamper_offset_sec;
    }
}

void ClockGuard::sync_authoritative_wall_clock(Seconds authoritative_wall_sec) {
    trusted_wall_sec_ = authoritative_wall_sec;
    has_restored_wall_ = true;
    restored_wall_sec_ = authoritative_wall_sec;
    restored_tamper_latched_ = false;
    restored_tamper_offset_sec_ = 0;
    tamper_latched_ = false;
    tamper_wall_offset_sec_ = 0;
}

}  // namespace ps4guard