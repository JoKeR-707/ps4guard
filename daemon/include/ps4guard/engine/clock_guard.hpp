#pragma once

#include "ps4guard/domain/types.hpp"
#include "ps4guard/hal/system_hal.hpp"

namespace ps4guard {

struct TickTiming {
    // Clamped monotonic delta billed to active gameplay (0 on detected suspend jumps).
    Seconds active_play_delta_sec = 0;
    // Raw non-negative monotonic delta applied to cooldown timers.
    Seconds elapsed_mono_delta_sec = 0;
    // Monotonic-anchored wall clock immune to PS4 Settings date/time changes.
    Seconds trusted_wall_sec = 0;
    // Edge-triggered flag when system wall clock diverges past threshold.
    bool tamper_detected = false;
    bool suspend_suspected = false;
};

// Decouples enforcement timing from the user-mutable PS4 system clock.
// Uses monotonic progression as the source of truth and anchors daily rollovers
// against a trusted wall reference that survives cold reboots even under active tampering.
class ClockGuard {
public:
    TickTiming advance(const ClockSample& sample);

    // Restores persisted clock anchor and tamper latch across a cold reboot.
    void restore_state(Seconds saved_wall_sec,
                       bool saved_tamper_latched,
                       Seconds saved_tamper_offset_sec);

    // Called when the authenticated control plane provides an external reference timestamp.
    void sync_authoritative_wall_clock(Seconds authoritative_wall_sec);

    Seconds trusted_wall_sec() const { return trusted_wall_sec_; }
    Seconds last_monotonic_sec() const { return last_mono_sec_; }
    bool is_tamper_latched() const { return tamper_latched_; }
    Seconds tamper_wall_offset_sec() const { return tamper_wall_offset_sec_; }

private:
    bool initialized_ = false;
    bool has_restored_wall_ = false;
    Seconds restored_wall_sec_ = 0;
    bool restored_tamper_latched_ = false;
    Seconds restored_tamper_offset_sec_ = 0;

    Seconds last_mono_sec_ = 0;
    Seconds trusted_wall_sec_ = 0;
    bool tamper_latched_ = false;
    Seconds tamper_wall_offset_sec_ = 0;
};

}  // namespace ps4guard