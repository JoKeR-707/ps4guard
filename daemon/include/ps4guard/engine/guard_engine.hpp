#pragma once

#include <deque>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

#include "ps4guard/domain/types.hpp"
#include "ps4guard/engine/clock_guard.hpp"
#include "ps4guard/hal/system_hal.hpp"

namespace ps4guard {

enum class TickOutcome {
    KillSwitchActive,
    NoActiveUser,
    AdminExempt,
    UnmanagedUser,
    OnHomeScreen,
    AllowedPlaying,
    AppBlocked,
    AppTerminatedOnLimit
};

class GuardEngine {
public:
    GuardEngine(ISystemHal& hal, PolicyConfig policy);

    // Executes one enforcement cycle. Intended to be driven at a ~1 Hz cadence.
    TickOutcome tick();

    // Runtime administration controls (invoked by the control-plane API).
    void update_policy(PolicyConfig new_policy, bool notify_changes = false);
    bool grant_bonus_time(UserId user_id, Seconds extra_sec, bool notify_user = false);
    void set_manual_lock(UserId user_id, bool locked, bool notify_user = false);
    bool set_app_timer(UserId user_id,
                       const TitleId& title_id,
                       Seconds duration_sec,
                       bool notify_user = false);
    bool set_scheduled_lock(UserId user_id, Seconds delay_sec, bool notify_user = false);
    void notify_pin_changed();
    std::pair<std::string, std::string> send_test_notification(
        std::optional<NotificationLang> override_lang = std::nullopt);
    void sync_authoritative_time(Seconds authoritative_wall_sec);
    bool terminate_foreground_app_by_admin();
    void record_external_audit(UserId user_id,
                               const TitleId& title_id,
                               AuditEventType type,
                               const std::string& detail);
    bool is_kill_switch_active() const { return kill_switch_latched_; }

    // State restoration/inspection hooks for persistence and telemetry.
    void restore_user_states(std::unordered_map<UserId, UserRuntimeState> states);
    RuntimeSnapshot capture_runtime_snapshot() const;
    void restore_runtime_snapshot(RuntimeSnapshot snapshot);
    Seconds trusted_wall_sec() const { return clock_guard_.trusted_wall_sec(); }
    bool is_clock_tamper_latched() const { return clock_guard_.is_tamper_latched(); }
    const std::unordered_map<UserId, UserRuntimeState>& user_states() const { return user_states_; }
    const PolicyConfig& policy() const { return policy_; }
    const std::deque<AuditEvent>& audit_log() const { return audit_log_; }
    static bool is_within_allowed_schedule(const UserPolicy& user_policy, Seconds trusted_wall_sec);

private:
    void sync_browser_restrictions(bool force_allow_all);
    bool advance_background_timers(const TickTiming& timing, UserId active_user);
    AppRule resolve_app_rule(const UserPolicy& user_policy, const TitleId& title_id) const;
    static AppRule resolve_app_rule_for(const PolicyConfig& policy,
                                        const UserPolicy& user_policy,
                                        const TitleId& title_id);
    bool resolve_notify_arabic(
        const NotificationSettings& settings,
        std::optional<NotificationLang> override_lang = std::nullopt) const;
    bool can_notify_critical() const;
    std::string resolve_app_display_name(const TitleId& title_id, bool is_ar) const;
    std::string resolve_user_display_name(UserId uid, const PolicyConfig& pol) const;
    void emit_policy_diff_notifications(const PolicyConfig& old_policy,
                                        const PolicyConfig& new_policy);
    static std::string format_duration_ar(Seconds sec);
    static std::string format_duration_en(Seconds sec);
    static std::string format_hm_ar(Seconds sec);
    static std::string format_hm_en(Seconds sec);
    void evaluate_warnings(const UserPolicy& user_policy,
                           UserRuntimeState& state,
                           const TitleId& title_id,
                           Seconds min_remaining_sec,
                           Seconds trusted_wall_sec);
    void block_app_with_notice(UserId user_id,
                               const ForegroundApp& app,
                               UserRuntimeState& state,
                               const std::string& notice,
                               const std::string& reason,
                               Seconds mono_now_sec,
                               Seconds trusted_wall_sec);
    void record_audit(Seconds wall_sec,
                      UserId user_id,
                      const TitleId& title_id,
                      AuditEventType type,
                      const std::string& detail);
    static std::string format_duration(Seconds sec);

    ISystemHal& hal_;
    PolicyConfig policy_;
    ClockGuard clock_guard_;
    std::unordered_map<UserId, UserRuntimeState> user_states_;
    std::deque<AuditEvent> audit_log_;
    bool kill_switch_latched_ = false;
    Seconds last_policy_notify_mono_sec_ = -1000;
};

}  // namespace ps4guard